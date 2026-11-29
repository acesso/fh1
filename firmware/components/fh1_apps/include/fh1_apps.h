// The apps layer: launcher, built-in apps, packages and the runtime for packaged apps.
#pragma once
void fh1_apps_start(void);      // call in the UI task (fh1_ui_async); opens the launcher
void fh1_apps_test_sound(void); // Devices > Sound > Test sound, from any task (the !soundtest command)
