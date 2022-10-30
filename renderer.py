import functions
import pygame
from pygame.locals import *
from pygame import mixer
pygame.mixer.pre_init(44100,16,2,4096)
mixer.init()
pygame.init()



class Renderer():
    def __init__(self,data):
        self.data = data

        self.original_gates = {
            "and": pygame.image.load("images/gates/and.png").convert_alpha(),
            "or": pygame.image.load("images/gates/or.png").convert_alpha(),
            "xor": pygame.image.load("images/gates/xor.png").convert_alpha(),
            "not": pygame.image.load("images/gates/not.png").convert_alpha()
        }
        
        self.original_inputs = {
            "one": pygame.image.load("images/inputs/one.png").convert_alpha(),
            "zero": pygame.image.load("images/inputs/zero.png").convert_alpha()
        }
        
        self.original_outputs = {
            "lamp": {
                "off":pygame.image.load("images/outputs/lamp_off.png").convert_alpha(),
                "on":pygame.image.load("images/outputs/lamp_on.png").convert_alpha()
            }
        }
        
        self.component_1_input = ["lamp"]
        self.component_2_inputs = ["and","or","xor","not"]
        
        self.rescale()
    
    def rescale(self):
        self.gates = {
            "and": pygame.transform.scale(self.original_gates.get("and"),(16*self.data.get("zoom"),16*self.data.get("zoom"))),
            "or": pygame.transform.scale(self.original_gates.get("or"),(16*self.data.get("zoom"),16*self.data.get("zoom"))),
            "xor": pygame.transform.scale(self.original_gates.get("xor"),(16*self.data.get("zoom"),16*self.data.get("zoom"))),
            "not": pygame.transform.scale(self.original_gates.get("not"),(16*self.data.get("zoom"),16*self.data.get("zoom")))
        }
        
        self.inputs = {
            "one": pygame.transform.scale(self.original_inputs.get("one"),(16*self.data.get("zoom"),16*self.data.get("zoom"))),
            "zero": pygame.transform.scale(self.original_inputs.get("zero"),(16*self.data.get("zoom"),16*self.data.get("zoom")))
        }
        
        self.outputs = {
            "lamp": {
                "off": pygame.transform.scale(self.original_outputs.get("lamp").get("off"),(16*self.data.get("zoom"),16*self.data.get("zoom"))),
                "on": pygame.transform.scale(self.original_outputs.get("lamp").get("on"),(16*self.data.get("zoom"),16*self.data.get("zoom"))),
            }
        }
        
        
    def Gates(self,SCREEN):
        for component in self.data["components"]:
            if component.get("type") in ["and","or","xor","or"]:
                coords = (
                    component.get("pos")[0]*self.data.get("zoom")*16,
                    component.get("pos")[1]*self.data.get("zoom")*16
                )
                SCREEN.blit(self.gates.get(component.get("type")),coords)
    
    
    def Inputs(self,SCREEN):
        for component in self.data["components"]:
            if component.get("type") in ["one","zero"]:
                coords = (
                    component.get("pos")[0]*self.data.get("zoom")*16,
                    component.get("pos")[1]*self.data.get("zoom")*16
                )
                SCREEN.blit(self.inputs.get(component.get("type")),coords)
                
                
    def Outputs(self,SCREEN):
        for component in self.data["components"]:
            if component.get("type") in ["lamp"]:
                coords = (
                    component.get("pos")[0]*self.data.get("zoom")*16,
                    component.get("pos")[1]*self.data.get("zoom")*16
                )
                if component.get("activated") == False:
                    SCREEN.blit(self.outputs.get(component.get("type")).get("off"),coords)
                else:
                    SCREEN.blit(self.outputs.get(component.get("type")).get("on"),coords)
                    
    def Cables(self,SCREEN):
        for component in self.data["components"]:
            input_index = -1
            for input in component.get("inputs"):
                input_index += 1
                if input != None:
                    other_component_pos = self.data.get("components")[input].get("pos")
                    start_pos = (
                        (other_component_pos[0]+1)*self.data.get("zoom")*16,
                        (other_component_pos[1]+0.5)*self.data.get("zoom")*16
                    )
                    if component.get("type") in self.component_1_input:
                        end_pos = (
                            (component.get("pos")[0])*self.data.get("zoom")*16,
                            (component.get("pos")[1]+0.5)*self.data.get("zoom")*16
                        )
                    if component.get("type") in self.component_2_inputs:
                        if input_index == 0:
                            end_pos = (
                                (component.get("pos")[0])*self.data.get("zoom")*16,
                                (component.get("pos")[1]+0.3)*self.data.get("zoom")*16
                            )
                        if input_index == 1:
                            end_pos = (
                                (component.get("pos")[0])*self.data.get("zoom")*16,
                                (component.get("pos")[1]+0.7)*self.data.get("zoom")*16
                            )
                    pygame.draw.line(SCREEN,(0,0,0),start_pos,end_pos,self.data.get("zoom"))
        







