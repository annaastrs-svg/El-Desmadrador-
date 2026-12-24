# Stuart-the-pacificst
Stuart is a Pacific battle bot (No weapon) inspired by [Valkyrie battlebot](https://battlebots.fandom.com/wiki/Valkyrie) 

!!!!  First prototipe [VIDEOOO](https://youtube.com/shorts/_oQeHBFWs6k?si=-mGRbVAu-Ur6TE87) !!!!

I did this project because back then i did [Laminax Bot](https://github.com/annaastrs-svg/Battle-Bot-) a battle bot that was inspired by [Bobmshell](https://battlebots.fandom.com/wiki/Bombshell), but I discovered a tod of components more that I can use.

This is the Wiring diagram of the robot. 
<img width="1650" height="870" alt="Captura de pantalla 2026-12-21 202708" src="https://github.com/user-attachments/assets/6723f0f5-8ffe-4f42-bf85-eb45dac5444a" />


The malenki is our driver as we know, we are going to use brushless motors (motores sin escobillas para mis compas) and, this kind of motors are weird so we will need a ESC 30A to connect it to the malenki, this ESC have other 3 wires that will be coneccted to the 3 ones in the engine, and the other side of the ESC have 2 energy wires, one to PWR- the red one lol, and the black one to PWR- lolx2 , then the ESC have like servo motors wires lol, the red one we are not going to use it, gnd to gnd and the power one to PMW in the malenki. 

one weird thing is that the N20 doesnt need ESC cus is brushed and the brushless well is brushless lol... so we will connect N20 direct to malenki.

yey thats all the diagram but in words JSJSJ.


Also I did this PCB becaus i wanted to understand better all the electronic inside famous battlebots.

| Eschematic              | PCB                                               | 3D                                |
| ----------------------- | ------------------------------------------------- | --------------------------------- |
|<img width="1485" height="905" alt="image" src="https://github.com/user-attachments/assets/4a460cf0-e90a-4a6c-b6ba-220d0b59f48f" />|<img width="1327" height="827" alt="Captura de pantalla 2026-12-19 105508" src="https://github.com/user-attachments/assets/a0502740-025e-4c1a-a359-202506c0e6f2" />|<img width="806" height="658" alt="Captura de pantalla 2026-12-19 105531" src="https://github.com/user-attachments/assets/a0ccb787-8e8e-4e50-b7ef-da8414c6002a" />
 

In the PCB I used a lott of components:
1 TC2030 ,
1 Malenki Nano , 
1 INA18 , 
1 ATiny1616-S , 
2 XT30PW_2_2_-N.G.B , 
1 Switch Botton , 
1 MCP1703_S0T23A , 
1 Electrolitic Capacitor , 
7 SMD Capacitor , 
10 SMD Resistor , 
1 Thermistor , 
5 SMD LED , 
1 Diode_TVS , 
3 Screw Terminals ,

oay so to talk more about our components. 

The XT30PW are battery and ESC connectors, they can handle 30 A jeje, the SW1 is our switch, its in series with the battery so if u open it, the circuit will stay open and the energy wont go by. 

we will use a shunt resistor 1mohm, this is a little recistence to check the energy, its good cus is small so it loses less energy and heat. 
the thermistor ntc gets in pair with a resistor so when we do this we create a energy divisor and his voltage change with the battery. 

we have 2 motors and the ESC that are bobinasm so when u cut the energy this things make like picos, so we will add a diode to avoid this jeje, also we will use capacitors, cus the motors need a lot of energy so we need this energy to stay stable. 

many of our components will need 3.3V like the ATiny, the MCP burns the diferent of voltajes and give it up like heat this is omg wao, we have some cvomponents that do the same but not the same JJASJSJS, like out local capacitors, that arent wired to a gpio, they are just there near the components. 

the ATiny checks all the components, temp, checks batterys, and much more, i think evryone know this guy. 

we have some leds for safety and atiny controls them so we can see the states. it goes from lower to higher, from 1 to 6. 

in our programmation side we used TC2030 is for programming its litteraly a cable, we programm the atiny with UPDI, they are alrdy conected in oue pcb. 

the malenki is the flysky listener, the motor driver. 

# CAD 
 cad [file](https://github.com/annaastrs-svg/Stuart-the-pacificst/blob/main/CAD/Staurt.stp)
CAD PROCCES:
<img width="1916" height="1135" alt="image" src="https://github.com/user-attachments/assets/e08d9130-0d53-41fc-89e7-bc41814b36cf" />

FINAL:
<img width="1917" height="1068" alt="image" src="https://github.com/user-attachments/assets/1821a3f8-1437-46a6-9513-7c7b14f2a8da" />

im not good at cad  :C
i tryued my best

# General Specifications
In a Battle bot, even if its pacifist you need to take care of your MCP inside, the baterys and etc.
you always need to leave a space specifically for the wheels so the wires won't hit with the wheels. 

The shape is a middle moon so the distributiion of weight its important, some times cus of gravity it will just hit the front.

But in the IRL robot you need to use diferent ones.
[BOM](https://github.com/annaastrs-svg/El-Desmadrador-/blob/main/BOM%20DESMADRADOR%20.csv)

Malenki Nano Creator [MarkR42](https://github.com/MarkR42/malenki-nano) im ur fan...
