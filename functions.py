from time import sleep
import pygame
from pygame.locals import *
pygame.init()
import button_framework_RT

SCREEN = pygame.display.set_mode(size=(1000,600),flags=pygame.RESIZABLE+pygame.SHOWN)



def Draw_text(text,font,text_color,x,y,SCREEN):
    img = font.render(text,True,text_color)
    SCREEN.blit(img, (x,y))
    
    