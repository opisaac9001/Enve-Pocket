#pragma once
#include "sync.hpp"
namespace pocket {
bool networking();
Profile savedProfile();
bool forget();
Text setup(Profile &p);
Text connectWifi(const Profile &p, bool pairing = false);
void wifiOff();
void showSetup(const Text &name, const Text &key, bool joined);
bool cancelRequested();
} // namespace pocket
