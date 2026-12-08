#pragma once
#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>
#include <vector>
#include "pins_cardputer_adv.h"
#define LCD M5Cardputer.Display
#define K_ESC 27
extern bool sdOk;
char readKey();
void header(const String &title);
int menu(const String &title, const std::vector<String> &items);
bool input(const String &prompt, String &out);
void message(const String &text);
void appWifi(); void appClock(); void appNotes(); void appFiles();
void appCalc(); void appStopwatch(); void appSnake(); void appInfo();
void appWeather(); void appMusic(); void appBrightness();
