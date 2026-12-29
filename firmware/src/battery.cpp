#include "battery.h"
#include "pins.h"
#include <Arduino.h>

static float readVolts(){
    int mv = analogReadMilliVolts(BAT_ADC);
    return mv*2/1000.0;
}

constexpr int POINTS = 7;
static const float volts[POINTS]  = {3.30, 3.60, 3.70, 3.80, 3.90, 4.00, 4.15};
static const int percents[POINTS] = {0,    8,    20,   45,   65,   80,   100};

int batteryPercent(){
    float v = readVolts();
    if (v < 2.5){ return -1;}
    if (v <=3.30){ return 0;}
    if (v >= 4.15){ return 100;}
    for (int i=0; i < POINTS - 1; i++){
        if (v <= volts[i + 1]){
            float part = (v - volts[i])/(volts[i +1] - volts[i]);
            return percents[i] + part * (percents[i +1] - percents[i]); 
        }
    }
    return 100;
}