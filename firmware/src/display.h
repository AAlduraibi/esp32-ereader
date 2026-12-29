#pragma once
#include <stdint.h>

enum class Style {
    Normal,
    Bold,
    Italic,
    Small
};

void displayInit();

void displayClear();

void displayText(int x, int y, const char* text);

void displayImage(const uint8_t* bits);

void displayRefresh();

void displaySetStyle(Style style);

int displayTextWidth(const char* text);

int displayTextAdvance(const char* text);

void displaySleep();