


from time import sleep


class Simulator():
    def __init__(self,data):
        self.data = data

        
    def First_Update(self):
        self.data["update"] = []
        for i in range(0,len(self.data.get("components"))):
            self.data["update"].append(i)
        self.Update()
      
            
    def Update(self):
        for component_index in self.data["update"]:
            component = self.data["components"][component_index]
            output_before_update = component.get("activated")
        
            
            #Outputs
            if component.get("type") == "lamp":
                if component.get("inputs") != [] and component.get("inputs") != [None]:
                    component["activated"] = self.data.get("components")[component.get("inputs")[0]].get("activated")
                    
            #Gates
            if component.get("type") == "and":
                inputs = self.Gates_2_Inputs(component)
                if inputs[0] and inputs[1]:
                    component["activated"] = True
                else:
                    component["activated"] = False
            if component.get("type") == "or":
                inputs = self.Gates_2_Inputs(component)
                if inputs[0] or inputs[1]:
                    component["activated"] = True
                else:
                    component["activated"] = False
            if component.get("type") == "xor":
                inputs = self.Gates_2_Inputs(component)
                if (inputs[0] or inputs[1]) and (not(inputs[0] and inputs[1])):
                    component["activated"] = True
                else:
                    component["activated"] = False
            if component.get("type") == "not":
                inputs = self.Gates_1_Input(component)
                if inputs[0] == False:
                    component["activated"] = True
                else:
                    component["activated"] = False
                
                    
            
            if component.get("activated") != output_before_update:
                other_component_index = -1
                for other_component in self.data["components"]:
                    other_component_index += 1
                    if component_index in other_component.get("inputs"):
                        self.data["update"].append(other_component_index)
            
        
        
    def Main(self):
        while self.data.get("run"):
            self.data["update"] = []
            for i in range(0,len(self.data.get("components"))):
                self.data["update"].append(i)
            self.Update()
            sleep(0.1)
            
            
            
    def Gates_2_Inputs(self,component):
        inputs = component.get("inputs")
        new_inputs = []
        for input in inputs:
            if input == None or input == "None":
                new_inputs.append(False)
            else:
                new_inputs.append(bool(self.data.get("components")[input].get("activated")))
        return new_inputs
    
    def Gates_1_Input(self,component):
        inputs = component.get("inputs")
        new_inputs = []
        for input in inputs:
            if input == None or input == "None":
                new_inputs.append(False)
            else:
                new_inputs.append(bool(self.data.get("components")[input].get("activated")))
        return new_inputs