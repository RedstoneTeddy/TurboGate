#include "file_dialog.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

#include "../utilities/file_handler.hpp"

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <shobjidl.h>
    #define GLFW_EXPOSE_NATIVE_WIN32
    #include <GLFW/glfw3native.h>
#else
    #include <cerrno>
    #include <cstdlib>
    #include <fcntl.h>
    #include <poll.h>
    #include <spawn.h>
    #include <sys/wait.h>
    #include <unistd.h>
    extern char** environ;
#endif

#ifdef _WIN32

// "Library-private" functions
namespace {
    // Windows gives us objects which have to be released again
    template <typename Type>
    class ComPointer {
    public:
        ComPointer() = default;
        ~ComPointer() {
            if (this->pointer != nullptr) {
                this->pointer->Release();
            }
        }
        ComPointer(const ComPointer&) = delete;
        ComPointer& operator=(const ComPointer&) = delete;

        Type* operator->() const { return this->pointer; }
        Type* Get() const { return this->pointer; }
        Type** Get_address() { return &this->pointer; }

    private:
        Type* pointer = nullptr;
    };

    class ComLibrary {
    public:
        ComLibrary() : result(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
        ~ComLibrary() {
            if (SUCCEEDED(this->result)) {
                CoUninitialize();
            }
        }
        ComLibrary(const ComLibrary&) = delete;
        ComLibrary& operator=(const ComLibrary&) = delete;

    private:
        HRESULT result;
    };

    void Check(HRESULT result) {
        if (FAILED(result)) {
            throw std::runtime_error("Windows can not open the file dialog (error " + std::to_string(result) + ")");
        }
    }

    std::wstring To_wide(const std::string& text) {
        return util::Text_to_path(text).wstring();
    }

    void Prepare_dialog(IFileDialog& dialog, const std::string& title, const std::filesystem::path& start_folder, FILEOPENDIALOGOPTIONS more_options) {
        FILEOPENDIALOGOPTIONS options = 0;
        Check(dialog.GetOptions(&options));
        Check(dialog.SetOptions(options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST | more_options));
        Check(dialog.SetTitle(To_wide(title).c_str()));
        ComPointer<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(start_folder.c_str(), nullptr, IID_PPV_ARGS(folder.Get_address())))) {
            dialog.SetFolder(folder.Get()); // If the folder does not exist, Windows uses the last one
        }
    }

    std::optional<std::filesystem::path> Show_dialog(IFileDialog& dialog, const engine::Window& window) {
        const HRESULT result = dialog.Show(glfwGetWin32Window(window.Get_window()));
        if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
            return std::nullopt;
        }
        Check(result);
        ComPointer<IShellItem> item;
        Check(dialog.GetResult(item.Get_address()));
        wchar_t* name = nullptr;
        Check(item->GetDisplayName(SIGDN_FILESYSPATH, &name));
        const std::filesystem::path path(name);
        CoTaskMemFree(name);
        return path;
    }
}


namespace engine {

    bool Can_show_file_dialog() {
        return true;
    }

    std::optional<std::filesystem::path> Ask_for_file(const Window& window, const std::string& title, const std::filesystem::path& start_folder, const FileFilter& filter) {
        const ComLibrary com;
        ComPointer<IFileOpenDialog> dialog;
        Check(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.Get_address())));
        Prepare_dialog(*dialog.Get(), title, start_folder, FOS_FILEMUSTEXIST);
        const std::wstring name = To_wide(filter.name);
        const std::wstring pattern = To_wide(filter.pattern);
        const std::array<COMDLG_FILTERSPEC, 2> filters = {{{name.c_str(), pattern.c_str()}, {L"All Files", L"*"}}};
        Check(dialog->SetFileTypes(static_cast<UINT>(filters.size()), filters.data()));
        return Show_dialog(*dialog.Get(), window);
    }

    std::optional<std::filesystem::path> Ask_for_new_name(const Window& window, const std::string& title, const std::filesystem::path& start_folder, const std::string& name) {
        const ComLibrary com;
        ComPointer<IFileSaveDialog> dialog;
        Check(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.Get_address())));
        Prepare_dialog(*dialog.Get(), title, start_folder, 0);
        Check(dialog->SetFileName(To_wide(name).c_str()));
        return Show_dialog(*dialog.Get(), window);
    }
}

#else

// "Library-private" functions
namespace {
    bool Is_installed(const std::string& program) {
        const char* path = std::getenv("PATH");
        std::string folders = path == nullptr ? "" : path;
        std::size_t start = 0;
        while (start < folders.size()) {
            const std::size_t end = std::min(folders.find(':', start), folders.size());
            if (access((folders.substr(start, end - start) + "/" + program).c_str(), X_OK) == 0) {
                return true;
            }
            start = end + 1;
        }
        return false;
    }

    // "zenity", "kdialog" or nothing. KDE has its own one, which looks nicer there.
    const std::string& Get_dialog_program() {
        static const std::string program = [] {
            const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
            const bool is_kde = desktop != nullptr && std::string(desktop).contains("KDE");
            const std::array<std::string, 2> programs = is_kde ? std::array<std::string, 2>{"kdialog", "zenity"} : std::array<std::string, 2>{"zenity", "kdialog"};
            for (const std::string& name : programs) {
                if (Is_installed(name)) {
                    return name;
                }
            }
            return std::string();
        }();
        return program;
    }

    // Starts the program directly and not with a shell, so special letters in a path are no problem
    std::optional<std::filesystem::path> Run_dialog(std::vector<std::string> arguments) {
        const std::runtime_error error("Failed to start " + arguments.at(0));
        std::array<int, 2> pipe_ends = {};
        if (pipe2(pipe_ends.data(), O_CLOEXEC) != 0) {
            throw error;
        }
        std::vector<char*> argument_pointers;
        for (std::string& argument : arguments) {
            argument_pointers.push_back(argument.data());
        }
        argument_pointers.push_back(nullptr);
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, pipe_ends[1], STDOUT_FILENO);
        pid_t process = 0;
        const int result = posix_spawnp(&process, argument_pointers[0], &actions, nullptr, argument_pointers.data(), environ);
        posix_spawn_file_actions_destroy(&actions);
        close(pipe_ends[1]);
        if (result != 0) {
            close(pipe_ends[0]);
            throw error;
        }

        // It writes the path when the user is done. Until then, answer the system, or it thinks that this program hangs.
        std::string output;
        while (true) {
            pollfd waiting = {pipe_ends[0], POLLIN, 0};
            if (poll(&waiting, 1, 50) > 0) {
                std::array<char, 4096> buffer;
                const ssize_t count = read(pipe_ends[0], buffer.data(), buffer.size());
                if (count > 0) {
                    output.append(buffer.data(), static_cast<std::size_t>(count));
                } else if (count == 0 || errno != EINTR) {
                    break;
                }
            }
            glfwPollEvents();
        }
        close(pipe_ends[0]);
        int status = 0;
        while (waitpid(process, &status, 0) == -1 && errno == EINTR) {}

        if (output.ends_with('\n')) {
            output.pop_back();
        }
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || output.empty()) {
            return std::nullopt; // Cancelled
        }
        return util::Text_to_path(output);
    }
}


namespace engine {

    bool Can_show_file_dialog() {
        return !Get_dialog_program().empty();
    }

    std::optional<std::filesystem::path> Ask_for_file(const Window&, const std::string& title, const std::filesystem::path& start_folder, const FileFilter& filter) {
        const std::string start = util::Path_to_text(start_folder / "");
        if (Get_dialog_program() == "kdialog") {
            return Run_dialog({"kdialog", "--title", title, "--getopenfilename", start, filter.pattern + "|" + filter.name + "\n*|All Files"});
        }
        return Run_dialog({"zenity", "--file-selection", "--title=" + title, "--filename=" + start,
                           "--file-filter=" + filter.name + " | " + filter.pattern, "--file-filter=All Files | *"});
    }

    std::optional<std::filesystem::path> Ask_for_new_name(const Window&, const std::string& title, const std::filesystem::path& start_folder, const std::string& name) {
        const std::string start = util::Path_to_text(start_folder / util::Text_to_path(name));
        if (Get_dialog_program() == "kdialog") {
            return Run_dialog({"kdialog", "--title", title, "--getsavefilename", start});
        }
        return Run_dialog({"zenity", "--file-selection", "--save", "--title=" + title, "--filename=" + start});
    }
}

#endif


// On every system
namespace engine {

    std::filesystem::path Get_start_folder(const std::filesystem::path& wanted_folder) {
        std::error_code ignored;
        return !wanted_folder.empty() && std::filesystem::is_directory(wanted_folder, ignored) ? wanted_folder : util::Get_home_folder();
    }
}
