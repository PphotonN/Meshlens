#pragma once
// Meshlens as the default program for 3D files.
//
// Windows 10/11 protect the user's own choice (UserChoice / UserChoiceLatest carry a hash), so a
// program may not take a format that the user gave to another program; only Settings may. What a
// program may do, and this does:
//   - formats nobody chose yet: Meshlens becomes their handler in HKCU\Software\Classes\.ext
//     (the earlier value is kept in HKCU\Software\Meshlens\Replaced for the uninstaller);
//   - the rest: open Settings → Default apps on Meshlens's own page, where the user confirms.
// Settings lists Meshlens because Setup registers its Capabilities in RegisteredApplications.

struct AssocState {
    int ours = 0;          // formats that open in Meshlens now
    int total = 0;         // formats Meshlens can open
    bool registered = false; // installed through Setup (Capabilities present)
};

AssocState QueryAssoc();

// Takes the free formats; opens Settings for the rest when openSettings. Returns the state after.
AssocState MakeDefault(bool openSettings);
