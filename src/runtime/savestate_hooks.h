// Maya - save states: the Windows functions tell the save state code about the host
// objects that the game holds through its 32-bit memory (see savestate.cpp).
#pragma once

void ss_track_file(void* handle, const char* host_path, const char* mode);
void ss_track_pipe(void* handle, int write_end);  // 0: the end read from, 1: written to
void ss_untrack_handle(void* handle);
void ss_track_cs(void* critical_section);
void ss_untrack_cs(void* critical_section);
void ss_track_mp3(void* cell, void* user, void* read_cb);
void ss_untrack_mp3(void* cell);
void ss_track_dsbuffer(void* buffer);
void ss_untrack_dsbuffer(void* buffer);
// The sound timer (a host thread) writes to the game's pipe only between these, and
// not while a state is being saved or loaded
void ss_timer_lock();
void ss_timer_unlock();
