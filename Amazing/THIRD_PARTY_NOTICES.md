# Third party components

- Plugin-SDK by DK22Pac and the GTA modding community. Linked from the user's SDK; its source tree is not copied. License: `third_party/PLUGIN-SDK-LICENSE.txt`.
- Dear ImGui 1.93.0 by Omar Cornut and contributors. Copied from the locally available vendor directory, including the Win32 and DX9 backends. License: `third_party/imgui/LICENSE.txt`.
- MinHook by Tsuda Kageyu, including Hacker Disassembler Engine by Vyacheslav Patkov. Copied from the provided `otriv_bashki/MinHook/original` directory. Notices remain in the source files; MinHook license: `third_party/minhook/LICENSE.txt`.
- The SAMP-API by LUCHARE, BlastHack Team, Northn and ARMOR was used as the reference for the common `CEntity::m_pGameEntity` field. The original per-version SAMP-API implementation is not linked or redistributed.
- Known SA-MP version entry-point labels were cross-checked against the locally supplied RakHook `samp.cpp`. They label diagnostics; they do not select hardcoded hooks or player layouts.
- The small R3 instruction fixtures in `tests/R3Fixture.h` were extracted from the user's supplied IDA database for compatibility checks. No complete SA-MP DLL or IDA database is included.
