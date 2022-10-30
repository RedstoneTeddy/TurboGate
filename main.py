from os import path as os_path
from os import chdir as os_chdir
import _thread
from timeit import default_timer as timeit_timer
import easygui
import button_framework_RT
import functions
import renderer
import simulator
import builder
import pygame
from pygame.locals import *
from pygame import mixer
pygame.mixer.pre_init(44100,16,2,4096)
mixer.init()
pygame.init()


directory = os_path.dirname(os_path.abspath(__file__))
os_chdir(directory) #Small Bugfix, that in some situations, the code_path isn't correct


data = {
    "fonts":{
        "20":pygame.font.Font('images/calibri.TTF',20),
        "24":pygame.font.Font('images/calibri.TTF',24),
        "30":pygame.font.Font('images/calibri.TTF',30),
        "40":pygame.font.Font('images/calibri.TTF',40)
    },
    "show_grid":True,
    "components":[],
    #gate: [Type,Pos,Inputs_list_index_of_gates,OUTPUTS_ONLY:activated - OTHER:output_on]
    "width":800,
    "height":600,
    "run":True,
    "start_clock_time":0,
    "mspf":0,
    "mspf_last":[],
    "zoom":4,
    "update":[]
}


# data["components"].append({"type":"one","pos":[5,5],"activated":True,"inputs":[]})
# data["components"].append({"type":"one","pos":[5,7],"activated":True,"inputs":[]})
# data["components"].append({"type":"and","pos":[7,6],"activated":False,"inputs":[0,1]})
# data["components"].append({"type":"lamp","pos":[9,6],"activated":False,"inputs":[2]})


SCREEN = pygame.display.set_mode(size=(data.get("width"),data.get("height")),flags=pygame.RESIZABLE+pygame.SHOWN)
pygame.display.set_caption('Logic Gates Simulator')
RENDERER = renderer.Renderer(data)
SIMULATOR = simulator.Simulator(data)
BUILDER = builder.Builder(data)
SIMULATOR.First_Update()

_thread.start_new_thread(SIMULATOR.Main,())
_thread.start_new_thread(BUILDER.Main,())

try:
    while data.get("run"):
        
        #Get new window-size
        data["width"] = pygame.display.get_surface().get_size()[0]
        data["length"] = pygame.display.get_surface().get_size()[1]

        SCREEN.fill((255,255,255))
        
        functions.Draw_text(f"MSPF: {data.get('mspf')}",data.get("fonts").get("24"),(0,0,0),5,5,SCREEN)


        RENDERER.Gates(SCREEN)
        RENDERER.Inputs(SCREEN)
        RENDERER.Outputs(SCREEN)
        RENDERER.Cables(SCREEN)
        
        if pygame.key.get_pressed()[K_KP_DIVIDE] == True:
            for x in range(0,data.get("width")//64+1):
                for y in range(0,data.get("height")//64+1):
                    pygame.draw.rect(SCREEN,(0,0,0),(x*16*data.get("zoom"),y*16*data.get("zoom"),64,64),1)
                

        component_index = -1
        for component in data["components"]:
            component_index += 1
            functions.Draw_text(str(component_index),data.get("fonts").get("20"),(0,0,0),component.get("pos")[0]*16*data.get("zoom")+25,component.get("pos")[1]*16*data.get("zoom")-15,SCREEN)


        pygame.display.update()
        for event in pygame.event.get():
            if event.type == pygame.QUIT:
                data["run"] = False
                
        #End Timer & calc mspf
        data["mspf_last"].append(int((timeit_timer() - data.get("start_clock_time"))*1000))
        #Start mspf timer
        data["start_clock_time"] = timeit_timer()
        if len(data.get("mspf_last")) > 100:
            del data["mspf_last"][0]
        data["mspf"] = 0
        for i in data["mspf_last"]:
            data["mspf"] += i    
        data["mspf"] = round(data.get("mspf")/100,1)     
        
except Exception:
    easygui.exceptionbox(msg="Error",title="Logic Gates Simulator Error")    
pygame.quit()