// Link-time stub for libopenvr_api.so (Linux ARM64).
//
// The OpenVR SDK's lib/linuxarm64/libopenvr_api.so has no
// SONAME, so linking against it directly bakes the build
// machine's absolute path into DT_NEEDED and the binary
// cannot find the library anywhere else. This stub carries
// SONAME libopenvr_api.so and the six C entry points the
// header's inline wrappers reference, so the executable
// records a plain "libopenvr_api.so" dependency, resolved
// at runtime via the $ORIGIN rpath to the real library
// shipped next to the executable. The stub itself is
// never distributed or loaded.
void VR_GetGenericInterface(void) {}
void VR_GetInitToken(void) {}
void VR_GetVRInitErrorAsEnglishDescription(void) {}
void VR_InitInternal2(void) {}
void VR_IsInterfaceVersionValid(void) {}
void VR_ShutdownInternal(void) {}
