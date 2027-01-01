# Third-Party Dependencies and Licensing

This file tracks the third-party libraries used by VirtualDecks and notes open
licensing items to resolve before the next public release (audit finding `M31`).

## Open Licence Decision

The README license badge points to `dubstep-warrior/DJDecks`, and the app links
against JUCE 9. Before publishing binaries or adding a root `LICENSE` file:

1. Verify the licence of the upstream repository (`dubstep-warrior/DJDecks`).
2. Confirm whether VirtualDecks will be distributed under AGPLv3-compatible
   terms (matching JUCE's open-source licence) or under a paid JUCE licence.
3. Add the chosen root `LICENSE` file and full third-party licence texts.

## Dependencies

### JUCE

- **Pinned commit:** `ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a` (`9.0.7`)
- **Repository:** https://github.com/juce-framework/JUCE
- **Licence:** AGPLv3 or commercial JUCE licence
- **Linking:** Static (via CMake `FetchContent`)

### TagLib

- **Pinned commit:** `016379cdfc04346686d0d97293ce4b08308233c8` (`v2.3.2`)
- **Repository:** https://github.com/taglib/taglib
- **Licence:** LGPL-2.1 or MPL-1.1
- **Linking:** Static (via CMake `FetchContent`)
- **Notice:** TagLib is statically linked into the application binary. Include
  the TagLib licence text and ensure compliance with your chosen MPL-1.1 /
  LGPL-2.1 obligations when redistributing builds.
