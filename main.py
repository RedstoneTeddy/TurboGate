from os import path as os_path
from os import chdir as os_chdir
import _thread
from timeit import default_timer as timeit_timer
import easygui
import button_framework_RT
import functions
import renderer
import simulator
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


data["components"].append({"type":"one","pos":[5,5],"activated":True,"inputs":[]})
data["components"].append({"type":"one","pos":[5,7],"activated":True,"inputs":[]})
data["components"].append({"type":"and","pos":[7,6],"activated":False,"inputs":[0,1]})
data["components"].append({"type":"lamp","pos":[9,6],"activated":False,"inputs":[2]})


SCREEN = pygame.display.set_mode(size=(data.get("width"),data.get("height")),flags=pygame.RESIZABLE+pygame.SHOWN)
pygame.display.set_caption('Logic Gates Simulator')
RENDERER = renderer.Renderer(data)
SIMULATOR = simulator.Simulator(data)
SIMULATOR.First_Update()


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