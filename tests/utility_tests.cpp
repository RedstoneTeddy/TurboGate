#include "test_tools.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <set>
#include <sstream>
#include <thread>

#include "../circuit/sorting.hpp"
#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_editor.hpp"
#include "../simulation/circuit_builder.hpp"
#include "../simulation/memory_file.hpp"
#include "../simulation/meter_recording.hpp"
#include "../utilities/file_handler.hpp"
#include "../utilities/log_handler.hpp"
#include "../utilities/png_file.hpp"
#include "../utilities/text.hpp"
#include "stb_image.h"

// Tests for utilities/ and for the small parts of simulation/ that work alone

using dSim::NodeKind;
using sim::Signal;

namespace {

    void Test_files_and_paths() {
        const TemporaryFolder folder;
        const std::string special_name = "\xC3\xA4\xC3\xB6\xC3\xBC \xE6\x97\xA5\xE6\x9C\xAC.txt";
        Check_text("Text after converting it to a path and back", util::Path_to_text(util::Text_to_path(special_name)), special_name);

        const std::string content("a\r\nb\0c\n\xFF", 8); // Nothing of this is allowed to change
        Write_file(folder.path / util::Text_to_path(special_name), content);
        Check("The file has the same content", util::Read_file(folder.path / util::Text_to_path(special_name)) == content);
        Write_file(folder.path / "empty.txt", "");
        Check("An empty file is no error", util::Read_file(folder.path / "empty.txt").empty());
        Check_error("Missing file", "missing.txt", [&] { util::Read_file(folder.path / "missing.txt"); });

        Check("The program is in its folder", std::filesystem::is_directory(util::Get_program_folder()));
        Check("The assets are next to the program", util::Get_asset_path("gates/and.png") == util::Get_program_folder() / "assets" / "gates/and.png");
        Check("There is a home folder", !util::Get_home_folder().empty());

        #ifndef _WIN32 // Windows does not use argv
            std::string texts[] = {"program", "first", "with space"};
            char* arguments[] = {texts[0].data(), texts[1].data(), texts[2].data()};
            Check("The program itself is not an argument", util::Get_arguments(3, arguments) == std::vector<std::string>{"first", "with space"});
            Check("No arguments", util::Get_arguments(1, arguments).empty());
        #endif
    }

    void Test_writing_files() {
        const TemporaryFolder folder;
        const std::filesystem::path path = folder.path / "file.txt";
        Check("A missing file is nothing", !util::Try_read_file(path));
        util::Write_file(path, "a long first text");
        util::Write_file(path, "second");
        Check("The old content is replaced", util::Try_read_file(path) == "second");
        const auto files = std::filesystem::directory_iterator(folder.path);
        Check_equal("Files in the folder, without a temporary one", static_cast<std::uint64_t>(std::distance(begin(files), end(files))), 1);

        std::filesystem::create_directories(folder.path / "folder" / "inside"); // A file can not replace a folder
        Check("Replacing a folder is an error", !Get_error([&] { util::Write_file(folder.path / "folder", "text"); }).empty());
        Check("The new file does not stay there", !std::filesystem::exists(folder.path / "folder.new"));

        const std::filesystem::path impossible = folder.path / "missing" / "file.txt";
        Check("Writing into a missing folder is an error", !Get_error([&] { util::Write_file(impossible, "text"); }).empty());
        Check("It does not create the folder", !std::filesystem::exists(impossible.parent_path()));
    }

    void Test_sorting() {
        std::unordered_map<dCircuit::ModuleId, dCircuit::Module> modules;
        const std::vector<std::string> names = {"B", "A", "C", "A"};
        for (std::size_t i = 0; i < names.size(); i++) {
            const dCircuit::ModuleId id = static_cast<dCircuit::ModuleId>(i + 1);
            modules[id].id = id;
            modules[id].name = names[i];
        }
        const auto get_ids = [](const std::vector<const dCircuit::Module*>& sorted) {
            std::vector<dCircuit::ModuleId> ids;
            for (const dCircuit::Module* module : sorted) {
                ids.push_back(module->id);
            }
            return ids;
        };
        Check("Sorted by id", get_ids(circuit::Sort_by_id(modules)) == std::vector<dCircuit::ModuleId>{1, 2, 3, 4});
        Check("Sorted by name, and the same names by id", get_ids(circuit::Sort_by_name(modules)) == std::vector<dCircuit::ModuleId>{2, 4, 1, 3});
        modules.clear();
        Check("Nothing to sort", circuit::Sort_by_id(modules).empty());
    }

    void Test_rectangle() {
        dEditor::Rectangle area;
        Check("It is empty at the start", area.Is_empty());
        area.Add({3, -2});
        Check("One point is not empty", !area.Is_empty());
        Check("One point has no size", area.Get_size() == dCircuit::GridPos{0, 0});
        area.Add({-1, 0}, {2, 5});
        Check("It grows in all directions", area.min == dCircuit::GridPos{-1, -2} && area.max == dCircuit::GridPos{3, 5});
        Check("Its size", area.Get_size() == dCircuit::GridPos{4, 7});
    }

    // Several threads write at the same time, and no line gets mixed up
    void Test_log() {
        const TemporaryFolder folder;
        const std::filesystem::path path = folder.path / "log.txt";
        util::Open_log(path);
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; t++) {
            threads.emplace_back([t] {
                for (int i = 0; i < 100; i++) {
                    util::Log_info("file_" + std::to_string(t), "message " + std::to_string(i));
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }

        // Warnings also go to the console
        std::stringstream console;
        std::streambuf* old_console = std::cerr.rdbuf(console.rdbuf());
        util::Log_info("a.cpp", "only for the file");
        util::Log_warning("b.cpp", "be careful");
        util::Log_error("c.cpp", "it is broken");
        std::cerr.rdbuf(old_console);
        Check("The console has the warning and the error", console.str().contains("be careful") && console.str().contains("it is broken"));
        Check("The console does not have the information", !console.str().contains("only for the file"));

        std::stringstream text(util::Read_file(path));
        std::vector<int> next_message(4, 0);
        int line_count = 0;
        for (std::string line; std::getline(text, line); line_count++) {
            if (line.ends_with('\r')) { // Windows ends every line of a text file with "\r\n"
                line.pop_back();
            }
            for (int t = 0; t < 4; t++) {
                if (line.contains("[file_" + std::to_string(t) + "]")) {
                    const std::string expected = " - info - [file_" + std::to_string(t) + "] - message " + std::to_string(next_message[static_cast<std::size_t>(t)]++);
                    Check("The line is complete: " + line, line.ends_with(expected));
                }
            }
        }
        Check_equal("Number of lines", static_cast<std::uint64_t>(line_count), 403);
        Check("Nothing is missing", next_message == std::vector<int>(4, 100));
    }

    // The names are used in the save files, so a missing or doubled one would destroy projects
    void Test_names() {
        const auto check = [](const std::string& what, const auto& names) {
            std::set<std::string_view> found;
            for (const std::string_view name : names) {
                Check(what + " has a name", !name.empty());
                Check(what + " is only there once: " + std::string(name), found.insert(name).second);
            }
        };
        check("Component type", dCircuit::component_type_names);
        check("Color", dCircuit::cable_color_names);
        check("Rotation", dCircuit::rotation_names);

        // These are in the files of the users, so they can never change
        const auto get_name = [](dCircuit::ComponentType type) { return std::string(dCircuit::component_type_names[std::to_underlying(type)]); };
        using enum dCircuit::ComponentType;
        Check_text("AND", get_name(AND), "AND");
        Check_text("BUFFER", get_name(BUFFER), "BUFFER");
        Check_text("MERGER", get_name(MERGER), "MERGER");
        Check_text("CLOCK", get_name(CLOCK), "CLOCK");
        Check_text("ROM", get_name(ROM), "ROM");
        Check_text("SWITCH", get_name(SWITCH), "SWITCH");
        Check_text("METER", get_name(METER), "METER");
        Check_text("SCREEN", get_name(SCREEN), "SCREEN");
        Check_text("MODULE", get_name(MODULE), "MODULE");
        Check_text("GROUP", get_name(GROUP), "GROUP");
        Check_text("COMMENT", get_name(COMMENT), "COMMENT");
        Check_text("NULL_OUTPUT", get_name(NULL_OUTPUT), "NULL_OUTPUT");
        Check_text("CABLE_NODE", get_name(CABLE_NODE), "CABLE_NODE");
        Check_text("DISK", get_name(DISK), "DISK");
        Check_text("MAGENTA", std::string(dCircuit::cable_color_names[std::to_underlying(dCircuit::CableColor::MAGENTA)]), "magenta");
        Check_text("Rotation up", std::string(dCircuit::rotation_names[std::to_underlying(dCircuit::Rotation::up)]), "up");
    }

    void Test_bit_masks() {
        Check_equal("1 bit", dSim::Get_bit_mask(1), 1);
        Check_equal("8 bits", dSim::Get_bit_mask(8), 0xFF);
        Check_equal("63 bits", dSim::Get_bit_mask(63), 0x7FFFFFFFFFFFFFFF);
        Check_equal("64 bits", dSim::Get_bit_mask(64), 0xFFFFFFFFFFFFFFFF);
        Check("The circuit and the simulator have the same limits", dCircuit::MAX_BIT_WIDTH == dSim::MAX_BIT_WIDTH
            && dCircuit::MAX_ADDRESS_BITS == dSim::MAX_ADDRESS_BITS && dCircuit::MAX_DELAY == dSim::MAX_DELAY);
    }

    void Test_memory_files() {
        const TemporaryFolder folder;
        const std::filesystem::path path = folder.path / "memory.bin";
        std::mt19937_64 random(1);
        for (const int data_bits : {1, 7, 8, 9, 16, 33, 63, 64}) {
            dSim::MemoryBlock memory{.node = 1, .address_bits = 5, .data_bits = data_bits, .writable = true};
            for (int i = 0; i < 32; i++) {
                memory.words.push_back(random() & dSim::Get_bit_mask(data_bits));
            }
            sim::Save_memory_file(path, memory);
            Check_equal("File size with " + std::to_string(data_bits) + " bits", std::filesystem::file_size(path), sim::Get_memory_file_size(5, data_bits));
            Check("The content is the same with " + std::to_string(data_bits) + " bits", sim::Load_memory_file(path, 5, data_bits) == memory.words);
        }

        // The lowest byte comes first, and half a word at the end is okay
        Write_file(path, "\x01\x02\x03");
        Check("Bytes are in the right order", sim::Load_memory_file(path, 2, 16) == std::vector<std::uint64_t>{0x0201, 0x0003, 0, 0});
        Write_file(path, "\xFF\xFF");
        Check("Bits that do not fit are removed", sim::Load_memory_file(path, 1, 4) == std::vector<std::uint64_t>{0xF, 0xF});
        Write_file(path, "");
        Check("An empty file gives only 0", sim::Load_memory_file(path, 1, 8) == std::vector<std::uint64_t>{0, 0});

        Write_file(path, "123");
        Check_error("3 bytes do not fit into 2 words", "too big", [&] { sim::Load_memory_file(path, 1, 8); });
        Check_error("Missing file", "missing.bin", [&] { sim::Load_memory_file(folder.path / "missing.bin", 1, 8); });
        Check_error("Missing folder", "Failed to write", [&] { sim::Save_memory_file(folder.path / "nothing" / "a.bin", dSim::MemoryBlock{.node = 1, .address_bits = 1, .data_bits = 8, .writable = true, .words = {1, 2}}); });

        Check_text("Size in MiB", sim::Get_memory_size_text(24, 8), "16777216 x 8 bits = 16 MiB");
        Check_text("Size with half bytes", sim::Get_memory_size_text(3, 5), "8 x 5 bits = 5 B");
    }

    // The text of the memory editor
    void Test_memory_text() {
        using Words = std::vector<std::uint64_t>;
        const auto parse = [](const std::string& text, int address_bits, int data_bits) {
            const sim::MemoryText result = sim::Parse_memory_text(text, address_bits, data_bits);
            Check("No error in \"" + text + "\": " + result.error, result.error.empty());
            return result.words;
        };
        const auto error = [](const std::string& text, int address_bits, int data_bits) {
            const sim::MemoryText result = sim::Parse_memory_text(text, address_bits, data_bits);
            Check("No words with an error", result.words.empty());
            return result.error;
        };

        Check("Empty", parse("", 4, 8).empty() && parse("  \n\n # only a comment", 4, 8).empty());
        Check("Spaces, commas, lines and 0x", parse("1 2,3\n0x4 0XfF\r\n", 4, 8) == Words{1, 2, 3, 4, 0xFF});
        Check("Comments", parse("A # B\nC // D\n// E", 4, 8) == Words{0xA, 0xC});
        Check("Jump to an address, the gap is 0", parse("1 @4 5 6", 4, 8) == Words{1, 0, 0, 0, 5, 6});
        Check("Jump back", parse("1 2 3 @1 9", 4, 8) == Words{1, 9, 3});
        Check("Groups with _", parse("FFFF_0000", 4, 32) == Words{0xFFFF0000});
        Check("Leading zeros do not count", parse("00000000000000000000001", 4, 8) == Words{1});
        Check("64 bits", parse("FFFFFFFFFFFFFFFF", 1, 64) == Words{~std::uint64_t{0}});
        Check("Full memory", parse("1 2 3 4", 2, 8) == Words{1, 2, 3, 4});
        Check("Binary", parse("0b101 0b1111_0000 A", 4, 8) == Words{5, 0xF0, 0xA});
        Check("A big 0B is hex", parse("0B 0B1", 4, 16) == Words{0xB, 0xB1});
        Check("Binary addresses", parse("@0b11 7", 4, 8) == Words{0, 0, 0, 7});
        Check("64 binary bits", parse("0b" + std::string(64, '1'), 1, 64) == Words{~std::uint64_t{0}});
        Check("Binary leading zeros do not count", parse("0b" + std::string(70, '0') + "1", 1, 8) == Words{1});

        Check_text("Not hex", error("1 2\n3 G4", 4, 8), "Line 2: \"G4\" is not a hex number");
        Check_text("Only 0x", error("0x", 4, 8), "Line 1: \"0x\" is not a hex number");
        Check_text("Not binary", error("0b102", 4, 8), "Line 1: \"0b102\" is not a binary number");
        Check_text("Only 0b", error("0b_", 4, 8), "Line 1: \"0b_\" is not a binary number");
        Check_text("Binary too big", error("0b1" + std::string(64, '0'), 4, 64), "Line 1: 0b1" + std::string(64, '0') + " is too big");
        Check_text("Binary too wide", error("0b10000", 4, 4), "Line 1: 0b10000 has more than 4 bits");
        Check_text("Too many bits", error("F 10", 4, 4), "Line 1: 10 has more than 4 bits");
        Check_text("One bit", error("2", 4, 1), "Line 1: 2 has more than 1 bit");
        Check_text("More than 64 bits", error("1FFFFFFFFFFFFFFFF", 4, 64), "Line 1: 1FFFFFFFFFFFFFFFF is too big");
        Check_text("Full", error("1 2 3 4 5", 2, 8), "Line 1: the memory is full, it has 4 words");
        Check_text("Address outside", error("\n@4", 2, 8), "Line 2: the address @4 is outside of the memory, the last one is 3");

        // From words to text and back
        Check_text("Text of words", sim::Memory_to_text({0xA, 0xFF, 0, 0}, 8, 8), "@00  0A FF");
        Check_text("Nothing", sim::Memory_to_text({0, 0}, 1, 8), "");

        // The text with the comments is kept next to the file, and only used while it fits
        Check("Name of the text file", sim::Get_memory_text_path("memory/Program.bin") == std::filesystem::path("memory/Program.bin.txt"));
        const std::string commented = "# Start\n01 02 // two words\n\n@3 0b100\n";
        Check("Same words", sim::Has_same_words(commented, {1, 2, 0, 4, 0, 0}, 3, 8));
        Check("Zeros at the end do not count", sim::Has_same_words(commented, {1, 2, 0, 4}, 2, 8) && sim::Has_same_words("", {0, 0}, 1, 8));
        Check("A RAM has written to it", !sim::Has_same_words(commented, {1, 2, 0, 5}, 3, 8));
        Check("More words in the file", !sim::Has_same_words(commented, {1, 2, 0, 4, 9}, 3, 8));
        Check("A text with an error never fits", !sim::Has_same_words("1 G", {1}, 3, 8));
        Check_equal("Used words: without the zeros at the end", sim::Count_used_words({0, 5, 0, 7, 0, 0}), 4);
        Check_equal("Used words: only zeros", sim::Count_used_words({0, 0}), 0);
        Check_equal("Used words: nothing", sim::Count_used_words({}), 0);
        std::mt19937_64 random(2);
        for (const int data_bits : {1, 4, 8, 12, 64}) {
            Words words(300);
            for (std::uint64_t& word : words) {
                word = random() & dSim::Get_bit_mask(data_bits);
            }
            words.back() = 1; // Zeros at the end are not written
            Check("Back from the text with " + std::to_string(data_bits) + " bits", parse(sim::Memory_to_text(words, 9, data_bits), 9, data_bits) == words);
        }

        // Saved like every other memory file
        const TemporaryFolder folder;
        const std::filesystem::path path = folder.path / "program.bin";
        sim::Save_memory_words(path, parse("1234 @3 ABCD", 3, 16), 16);
        Check_text("Bytes in the file", util::Try_read_file(path).value_or(""), std::string("\x34\x12\0\0\0\0\xCD\xAB", 8));
        Check("Loaded again", sim::Load_memory_file(path, 3, 16) == Words{0x1234, 0, 0, 0xABCD, 0, 0, 0, 0});
    }

    void Test_meter_views() {
        sim::MeterRecording recording(5, 100);
        Check("There is nothing at the start", recording.Get_view(0, 10, 1.0).segments.empty() && recording.Get_view(0, 10, 1.0).known_from == 10);
        recording.Add(0, 1);
        recording.Add(0, 2); // The user has changed a switch before the first tick
        Check("Only the last value of a tick counts", recording.Get_samples().size() == 1 && recording.Get_samples()[0].value == 2);
        recording.Add(10, 3);
        recording.Add(20, 4);

        dSim::MeterView view = recording.Get_view(5, 15, 1.0);
        Check("Node and end", view.node == 5 && view.end_tick == 15 && view.known_from == 0);
        Check_equal("Segments", view.segments.size(), 2);
        Check("The first one starts with the view", view.segments[0].tick == 5 && view.segments[0].value == 2 && !view.segments[0].is_busy);
        Check("The second one starts with the change", view.segments[1].tick == 10 && view.segments[1].value == 3);
        view = recording.Get_view(50, 60, 1.0);
        Check("After the last change", view.segments.size() == 1 && view.segments[0].tick == 50 && view.segments[0].value == 4);

        const auto get_views = [&recording](const dSim::MeterRequest& request, std::uint64_t tick) {
            return sim::Get_meter_views(request, tick, [&recording](dSim::NodeIndex) -> const sim::MeterRecording& { return recording; });
        };
        Check_equal("One view for every wanted meter", get_views({{5, 5, 5}, false, 0, 10, 1.0}, 30).size(), 3);
        Check("Follow shows the newest ticks", get_views({{5}, true, 0, 12, 1.0}, 30).at(0).segments.at(0).tick == 18 && get_views({{5}, true, 0, 12, 1.0}, 30).at(0).end_tick == 30);
        Check("Follow at the beginning", get_views({{5}, true, 0, 100, 1.0}, 30).at(0).segments.at(0).tick == 0);
        Check_equal("Nobody knows the future", get_views({{5}, false, 25, 100, 1.0}, 30).at(0).end_tick, 30);
        view = get_views({{5}, false, 1000, 100, 1.0}, 30).at(0);
        Check("A view in the future has no length", view.end_tick == 30 && std::all_of(view.segments.begin(), view.segments.end(), [](const auto& segment) { return segment.tick == 30; }));
    }

    // Wrong circuits have to be noticed when they are built, and not crash later in the simulation
    void Test_builder_errors() {
        sim::CircuitBuilder builder;
        const Signal one = builder.Add_source(1);
        const Signal byte = builder.Add_source(8);
        const Signal gate = builder.Add_gate(NodeKind::AND, false, 8);
        const Signal memory = builder.Add_memory(true, 4, 8);
        Check_error("0 bits", "Invalid bit width", [&] { builder.Add_source(0); });
        Check_error("65 bits", "Invalid bit width", [&] { builder.Add_source(65); });
        Check_error("Merging to 65 bits", "Invalid bit width", [&] { sim::Merge({sim::Repeat(byte, 8), one}); });
        Check_error("Splitting after the end", "do not exist", [&] { sim::Split(byte, 5, 4); });
        Check_error("Splitting before the start", "do not exist", [&] { sim::Split(byte, -1); });
        Check_error("Clock without a period", "half period", [&] { builder.Add_clock(0); });
        Check_error("A source is not a gate", "Add_gate", [&] { builder.Add_gate(NodeKind::SOURCE, false, 1); });
        Check_error("No delay", "Invalid delay", [&] { builder.Add_delay(1, 0); });
        Check_error("Too much delay", "Invalid delay", [&] { builder.Add_delay(1, dSim::MAX_DELAY + 1); });
        Check_error("No address", "address bits", [&] { builder.Add_memory(true, 0, 8); });
        Check_error("Too many address bits", "address bits", [&] { builder.Add_memory(true, dSim::MAX_ADDRESS_BITS + 1, 8); });
        Check_error("Too many words", "too big", [&] { builder.Add_memory(false, 1, 8, {1, 2, 3}); });
        Check_error("Wrong width", "expected 8", [&] { builder.Connect(gate, {one}); });
        Check_error("A source has no inputs", "Connect", [&] { builder.Connect(byte, {one}); });
        Check_error("A RAM needs 3 inputs", "number of inputs", [&] { builder.Connect(memory, {sim::Split(byte, 0, 4)}); });
        Check_error("Not connected", "no inputs", [&] { builder.Build(); });

        builder.Connect(gate, {byte, byte});
        builder.Connect(memory, {sim::Split(byte, 0, 4), gate, one});
        builder.Add_delay(1, 5, {one});
        builder.Add_meter(1, {one});
        Check("Now it works", Get_error([&] { builder.Build(); }).empty());
        Check_equal("Only gates and buffers are counted", static_cast<std::uint64_t>(builder.Get_gate_count()), 2);
    }

    // Every picture is read again with stb_image, the same library that loads the icons
    void Test_png() {
        const auto check_picture = [](const std::string& what, int width, int height, const std::function<std::array<unsigned char, 3>(int, int)>& color) {
            std::vector<unsigned char> rgba;
            for (int y = 0; y < height; y++) {
                for (int x = 0; x < width; x++) {
                    const auto [r, g, b] = color(x, y);
                    rgba.insert(rgba.end(), {r, g, b, static_cast<unsigned char>(x % 7)}); // The alpha is not saved
                }
            }
            const std::string png = util::Encode_png(width, height, rgba);
            int read_width = 0;
            int read_height = 0;
            int channels = 0;
            unsigned char* pixels = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(png.data()), static_cast<int>(png.size()), &read_width, &read_height, &channels, 3);
            Check(what + ": it can be read", pixels != nullptr && read_width == width && read_height == height && channels == 3);
            bool is_same = pixels != nullptr;
            for (std::size_t i = 0; is_same && i < static_cast<std::size_t>(width * height); i++) {
                is_same = std::equal(pixels + i * 3, pixels + i * 3 + 3, rgba.begin() + static_cast<std::ptrdiff_t>(i * 4));
            }
            stbi_image_free(pixels);
            Check(what + ": the same pixels", is_same);
            return png.size();
        };
        const std::size_t flat_size = check_picture("One color", 800, 600, [](int, int) { return std::array<unsigned char, 3>{240, 241, 245}; });
        Check("One color is small", flat_size < 20'000);
        check_picture("One pixel", 1, 1, [](int, int) { return std::array<unsigned char, 3>{1, 2, 3}; });
        check_picture("Stripes", 123, 45, [](int x, int y) { return std::array<unsigned char, 3>{static_cast<unsigned char>(x * 3), static_cast<unsigned char>(y * 5), static_cast<unsigned char>((x / 10) * 40)}; });
        std::mt19937 random(7);
        check_picture("Noise", 97, 61, [&random](int, int) {
            return std::array<unsigned char, 3>{static_cast<unsigned char>(random()), static_cast<unsigned char>(random()), static_cast<unsigned char>(random())};
        });
        check_picture("Wider than the window of DEFLATE", 12'000, 3, [](int x, int y) { return std::array<unsigned char, 3>{static_cast<unsigned char>(x / 100), static_cast<unsigned char>(y), 0}; });
        check_picture("Long same rows", 300, 300, [](int x, int) { return std::array<unsigned char, 3>{static_cast<unsigned char>(x % 5 == 0 ? 255 : 0), 0, 0}; });
        Check_error("A wrong size", "wrong size", [] { util::Encode_png(2, 2, std::vector<unsigned char>(3)); });
    }

    void Test_number_texts() {
        Check_text("Hex with leading zeros", util::Format_hex(0xF8, 12), "0x0F8");
        Check_text("Hex of 1 bit", util::Format_hex(1, 1), "0x1");
        Check_text("Hex of 64 bits", util::Format_hex(~std::uint64_t{0}, 64), "0xFFFFFFFFFFFFFFFF");
        Check_text("Binary with leading zeros", util::Format_binary(5, 6), "0b000101");
        Check_text("Binary of 1 bit", util::Format_binary(0, 1), "0b0");
        Check_text("Binary of 64 bits", util::Format_binary(~std::uint64_t{0}, 64), "0b" + std::string(64, '1'));
        Check_text("1 bit", util::Format_value(1, 1), "1");
        Check_text("A small number", util::Format_value(5, 8), "5\n0x05\n0b0000 0101");
        Check_text("Negative if signed", util::Format_value(0xFE, 8), "254 (signed: -2)\n0xFE\n0b1111 1110");
        Check_text("Odd width", util::Format_value(0b10011, 5), "19 (signed: -13)\n0x13\n0b1 0011");
        Check_text("64 bits", util::Format_value(~std::uint64_t{0}, 64).substr(0, 35), "18446744073709551615 (signed: -1)\n0");
    }

    void Test_file_names() {
        Check_text("Forbidden letters", util::To_file_name("a/b\\c:d*e?f\"g<h>i|j"), "a_b_c_d_e_f_g_h_i_j");
        Check_text("Everything else stays", util::To_file_name("ALU 2 (fast) - Übertrag.v2"), "ALU 2 (fast) - Übertrag.v2");
        Check_text("Lower case with umlauts", util::To_lower("ÄÖÜ Straße ABC"), "äöü straße abc");
    }

    void Test_match_rank() {
        Check("The same name", util::Get_match_rank("XOR", "xor") == 0);
        Check("The start of the name", util::Get_match_rank("XNOR", "xn") == 1);
        Check("The start of a word", util::Get_match_rank("Number Display", "disp") == 2);
        Check("Somewhere inside", util::Get_match_rank("NAND", "and") == 3);
        Check("Not at all", !util::Get_match_rank("Lamp", "xor").has_value());
        Check("An empty search fits everything", util::Get_match_rank("Lamp", "") == 3);
        Check("Umlauts", util::Get_match_rank("Zähler", "ZÄH") == 1);
    }
}


std::vector<Test> Get_utility_tests() {
    return {
        {"Files and paths", Test_files_and_paths},
        {"Writing files", Test_writing_files},
        {"Sorting by id and name", Test_sorting},
        {"Rectangle around points", Test_rectangle},
        {"Log", Test_log},
        {"Names of types and colors", Test_names},
        {"Bit masks and limits", Test_bit_masks},
        {"Memory files", Test_memory_files},
        {"Text of the memory editor", Test_memory_text},
        {"View of a signal meter", Test_meter_views},
        {"Errors while building a circuit", Test_builder_errors},
        {"PNG pictures", Test_png},
        {"Numbers as text", Test_number_texts},
        {"Ranking of search results", Test_match_rank},
        {"File names and lower case", Test_file_names}
    };
}
