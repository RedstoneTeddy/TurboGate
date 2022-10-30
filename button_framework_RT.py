import pygame
from pygame.locals import *
from pygame import mixer
pygame.mixer.pre_init(44100,16,2,4096)
mixer.init()
pygame.init()

def Get_between(size,test):
    result = False
    if size[0] > size[1]:
        if test >= size[1] and test <= size[0]:
           result = True 
    else:
        if test >= size[0] and test <= size[1]:
           result = True 
    return result

def Click_detection(pos,size,mouse_button=-1): #mouse_button=-1 => disable need of mouse click
    result = True
    if mouse_button != -1:
        mouse_pressed = pygame.mouse.get_pressed()
        if mouse_pressed[mouse_button] == False:
            result = False
    mouse_pos = pygame.mouse.get_pos()
    if Get_between([pos[0],pos[0]+size[0]],mouse_pos[0]) == False:
        result = False
    if Get_between([pos[1],pos[1]+size[1]],mouse_pos[1]) == False:
        result = False
    return result

class Button():
    def __init__(self,pos,img_path,scale_img=None,mouse_button=0,no_alpha=False):
        self.pos = pos #List [x,y]
        if no_alpha == False:
            self.original_img = pygame.image.load(img_path).convert_alpha()
        else:
            self.original_img = pygame.image.load(img_path).convert()
        self.mouse_button = mouse_button
        if scale_img == None: #List [width, height]
            self.img = self.original_img
        else:
            self.img = pygame.transform.scale(self.original_img,scale_img)
            
    def New_data(self,new_pos=None,new_img_path=None,new_scale=None):
        if new_pos != None:
            self.pos = new_pos
        if new_img_path != None:
            original_size = self.img.get_size()
            self.original_img = pygame.image.load(new_img_path).convert_alpha()
            self.img = pygame.transform.scale(self.original_img,original_size)
        if new_scale != None:
            self.img = pygame.transform.scale(self.original_img,new_scale)
        
    def Update(self,SCREEN):
        SCREEN.blit(self.img,self.pos)
        if Click_detection(self.pos,self.img.get_size(),self.mouse_button):
            return True
        else:
            return False

class Oneclick_button(Button):
    def __init__(self,pos,img_path,scale_img=None,mouse_button=0):
        super().__init__(pos,img_path,scale_img,mouse_button)
        self.clicked = False
    #The Function Update is in the Parent-Class
    def Update(self,SCREEN):
        SCREEN.blit(self.img,self.pos)
        if self.clicked == False:
            if Click_detection(self.pos,self.img.get_size(),self.mouse_button):
                self.clicked = True
                return True
            else:
                return False
        else:
            mouse_pressed = pygame.mouse.get_pressed()
            if mouse_pressed[self.mouse_button] == False:
                self.clicked = False
            return False

class Hover_button(Button):
    def __init__(self,pos,img_path,scale_img=None):
        super().__init__(pos,img_path,scale_img,-1) #-1 for mouse_button disables the check for the mouse press
        
        
class Responsive_oneclick_button(Oneclick_button):
    def __init__(self,pos,img_path,scale_percentage=0,scale_img=None,mouse_button=0,scale_direction=[True,True]): #scale_direction=[Horizontal,Vertical]
        super().__init__(pos,img_path,scale_img,mouse_button)
        self.scale_percentage = 1 + (scale_percentage/100)
        self.scale_direction = scale_direction
        self.prescale = self.img.get_size()
        self.clicked = False
    def New_data(self,new_pos=None,new_img_path=None,new_scale=None):
        super().New_data(new_pos,new_img_path,new_scale)
        if new_scale != None:
            self.prescale = self.img.get_size()
    def Update(self,SCREEN):
        SCREEN.blit(self.img,self.pos)
        if Click_detection(self.pos,self.img.get_size(),-1):
            new_scale = [self.prescale[0],self.prescale[1]]
            if self.scale_direction[0] == True:
                new_scale[0] = new_scale[0]*self.scale_percentage
            if self.scale_direction[1] == True:
                new_scale[1] = new_scale[1]*self.scale_percentage
            super().New_data(new_scale=new_scale)
            mouse_pressed = pygame.mouse.get_pressed()
            if mouse_pressed[self.mouse_button] == True:
                if self.clicked == False:
                    self.clicked = True
                    return True
                else:
                    return False            
            else:
                self.clicked = False
                return False
        else:
            super().New_data(new_scale=self.prescale)
            return False
        
class Toggle_button(Oneclick_button):
    def __init__(self,pos,img_paths,scale_img=None,mouse_button=0,status=0):
        for img in img_paths:
            super().__init__(pos,img,scale_img,mouse_button)
        
        self.original_img_paths = img_paths
        self.status = status
        super().New_data(new_img_path=self.original_img_paths[self.status])
        
    def Update(self,SCREEN):
        if super().Update(SCREEN) == True:
            self.status += 1
            if self.status >= len(self.original_img_paths):
                self.status = 0
            super().New_data(new_img_path=self.original_img_paths[self.status])
            
    def Getstatus(self):
        return self.status
    
class Responsive_toggle_button(Responsive_oneclick_button):
    def __init__(self,pos,img_paths,scale_percentage,scale_img=None,mouse_button=0,scale_direction=[True,True],status=0):
        for img in img_paths:
            super().__init__(pos,img,scale_percentage,scale_img,mouse_button,scale_direction)
        
        self.original_img_paths = img_paths
        self.status = status
        super().New_data(new_img_path=self.original_img_paths[self.status],new_scale=self.prescale)
        
    def Update(self,SCREEN):
        if super().Update(SCREEN) == True:
            self.status += 1
            if self.status >= len(self.original_img_paths):
                self.status = 0
            super().New_data(new_img_path=self.original_img_paths[self.status],new_scale=self.prescale)
        
    def Getstatus(self):
        return self.status
        
        
        
        