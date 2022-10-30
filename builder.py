import easygui
import pygame
from pygame.locals import *
from time import sleep
pygame.init()

class Builder():
    def __init__(self,data):
        self.data = data

    def Main(self):
        while True:
            sleep(0.1)
            pressed_keys = pygame.key.get_pressed()
            if pressed_keys[K_KP_MINUS] == True:
                pos = self.Calc_pos()
                for component_index in range(0,len(self.data.get("components"))):
                    if self.data.get("components")[component_index].get("pos") == pos:
                        self.Delete(component_index)
            if pressed_keys[K_KP_PLUS] == True:
                pos = self.Calc_pos()
                name = easygui.enterbox("Name of the component","Builder")
                inputs = eval(easygui.enterbox("All the inputs, not plugged in = None","Builder"))
                if name == "one":
                    self.data["components"].append({"type":name,"pos":pos,"activated":True,"inputs":inputs})
                else:
                    self.data["components"].append({"type":name,"pos":pos,"activated":False,"inputs":inputs})
            if pressed_keys[K_KP_MULTIPLY] == True:
                pos = self.Calc_pos()
                for component_index in range(0,len(self.data.get("components"))):
                    if self.data.get("components")[component_index].get("pos") == pos:
                        name = easygui.enterbox("Name of the component","Builder")
                        inputs = eval(easygui.enterbox("All the inputs, not plugged in = None","Builder"))
                        if name == "one":
                            self.data["components"][component_index] = {"type":name,"pos":pos,"activated":True,"inputs":inputs}
                        else:
                            self.data["components"][component_index] = {"type":name,"pos":pos,"activated":False,"inputs":inputs}
                        
                
    def Calc_pos(self):
        mouse_pos = pygame.mouse.get_pos()
        pos = [
            int(mouse_pos[0]/16/self.data.get("zoom")),
            int(mouse_pos[1]/16/self.data.get("zoom"))
        ]
        return pos
        
    
    def Delete(self,delete_index):
        del self.data["components"][delete_index]
        for other_component in self.data["components"]:
            for other_input_index in range(1,len(other_component["inputs"])):
                if other_input_index == delete_index:
                    other_component["inputs"][other_input_index] = None
                if other_input_index > delete_index:
                    other_component["inputs"][other_input_index] -= 1







