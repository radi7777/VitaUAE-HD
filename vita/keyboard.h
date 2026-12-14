// The on-screen keyboard. It covers the lower half of the screen.
#pragma once

enum { KEYBOARD_TOP = 544 - 270 };

void keyboard_init();
void keyboard_language(bool german_keys, bool german_hint);
bool keyboard_shown();
void keyboard_show(bool on);           // releases all keys when it goes
void keyboard_input(unsigned buttons); // what is pressed now, once per frame
void keyboard_draw();                  // inside a scene
