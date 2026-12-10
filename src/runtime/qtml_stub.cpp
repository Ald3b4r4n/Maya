// Maya - QuickTime calls of the game. Movies are not played yet: opening a movie
// fails, which the game treats as "no movie" and goes on.
#include "QTML.h"
#include <cstring>

extern "C" {

int16_t CCALL InitializeQTML_c(int32_t) { return 0; }
void CCALL TerminateQTML_c(void) {}
void* CCALL CreatePortAssociation_c(void*, void*, int32_t) { return (void*)4; }
void CCALL DestroyPortAssociation_c(void*) {}
void CCALL SetGWorld_c(void*, void*) {}
uint8_t* CCALL c2pstr_c(char* aStr) { return (uint8_t*)aStr; }
int16_t CCALL PtrToHand_c(const void*, PTR32(void*)* dstHndl, int32_t) {
    *dstHndl = (void**)5;
    return 0;
}
int16_t CCALL FSMakeFSSpec_c(int16_t, int32_t, char*, void*) { return 0; }
int16_t CCALL QTSetDDPrimarySurface_c(void*, uint32_t) { return 0; }
int32_t CCALL NativeEventToMacEvent_c(void*, void*) { return 0; }
int16_t CCALL EnterMovies_c(void) { return 0; }
void CCALL ExitMovies_c(void) {}
void CCALL StartMovie_c(void*) {}
void CCALL StopMovie_c(void*) {}
uint8_t CCALL IsMovieDone_c(void*) { return 1; }
void CCALL DisposeMovie_c(void*) {}
int16_t CCALL OpenMovieFile_c(const void*, int16_t* resRefNum, int8_t) {
    if (resRefNum) *resRefNum = 0;
    return -43;  // fnfErr
}
int16_t CCALL CloseMovieFile_c(int16_t) { return 0; }
int16_t CCALL NewMovieFromFile_c(PTR32(void)* theMovie, int16_t, int16_t*, uint8_t*, int16_t, uint8_t*) {
    if (theMovie) *theMovie = nullptr;
    return -43;
}
void CCALL GetMovieBox_c(void*, void* boxRect) {
    if (boxRect) std::memset(boxRect, 0, 8);
}
void* CCALL NewMovieController_c(void*, const void*, int32_t) { return nullptr; }
void CCALL DisposeMovieController_c(void*) {}
int16_t CCALL QTRegisterAccessKey_c(uint8_t*, int32_t, void*) { return 0; }
int16_t CCALL QTUnregisterAccessKey_c(uint8_t*, int32_t, void*) { return 0; }
void* CCALL MCIsPlayerEvent_c(void*, const void*) { return nullptr; }
void* CCALL MCDoAction_c(void*, int16_t, void*) { return nullptr; }

}
