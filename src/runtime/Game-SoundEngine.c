/**
 *
 *  Copyright (C) 2019-2026 Roman Pauer
 *
 *  Permission is hereby granted, free of charge, to any person obtaining a copy of
 *  this software and associated documentation files (the "Software"), to deal in
 *  the Software without restriction, including without limitation the rights to
 *  use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 *  of the Software, and to permit persons to whom the Software is furnished to do
 *  so, subject to the following conditions:
 *
 *  The above copyright notice and this permission notice shall be included in all
 *  copies or substantial portions of the Software.
 *
 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 *  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 *  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 *  SOFTWARE.
 *
 */

#if (defined(__WIN32__) || defined(__WINDOWS__)) && !defined(_WIN32)
#define _WIN32
#endif

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

#include <stdlib.h>
#include <string.h>
#include "Game-SoundEngine.h"
#include "MSS.h"
#include "Game-DataFiles.h"
#include "Game-Memory.h"
#include "savestate_hooks.h"
#include "WinApi-kernel32.h"

typedef struct _SE_struc_4 // final size
{
    PTR32(struct _SE_struc_4) Next;
    int32_t RecordHandle;
    uint32_t RecordSize;
    PTR32(uint8_t) RecordData;
    uint32_t se4_f10;
    int32_t RecordOffset;
    uint32_t RecordKey;
    uint32_t BufferOffset;
    uint32_t BufferAvailable;
    uint32_t se4_f24;
    PTR32(uint8_t) BufferPtr;
    int32_t RecordSize_16;
    uint32_t se4_f30;
    uint16_t se4_f34;
    uint16_t se4_f36;
    uint16_t se4_f38;
    uint8_t se4_f3A;
    uint8_t se4_f3B;
    uint8_t se4_f3C;
    uint8_t se4_f3D;
    uint8_t se4_f3E;
    uint8_t se4_f3F;
    uint8_t se4_f40;
    uint8_t se4_f41;
    uint8_t se4_f42;
    uint8_t se4_f43;
    uint32_t se4_f44;
    uint32_t se4_f48;
    uint32_t se4_f4C;
    uint32_t se4_f50;
} SE_struc_4;


typedef struct _SE_struc_9 // final size
{
    PTR32(struct _SE_struc_9) Next;
    PTR32(struct _SE_struc_3) data9_3;
    uint32_t se9_f08;
    PTR32(struct _SE_struc_4) data9_4;
    uint32_t se9_f10;
    PTR32(uint8_t) BufferPtr;
    int32_t RecordOffset;
    PTR32(void) Stream;
    uint32_t se9_f20;
    uint32_t BufferAvailable;
    uint32_t BufferOffset;
    uint32_t se9_f2C;
    int32_t se9_f30;
    uint32_t se9_f34;
    uint32_t se9_f38;
    uint32_t se9_f3C;
    uint32_t se9_f40;
    uint32_t se9_f44;
    uint32_t se9_f48;
    uint32_t se9_f4C;
    uint32_t se9_f50;
    uint32_t se9_f54;
    uint32_t se9_f58;
    uint32_t se9_f5C;
    uint32_t se9_f60;
    uint32_t se9_f64;
    uint32_t se9_f68;
    uint32_t se9_f6C;
    uint32_t se9_f70;
    uint8_t se9_f74;
    uint8_t se9_f75;
    uint8_t se9_f76;
    uint8_t se9_f77;
    uint32_t se9_f78;
    uint32_t se9_f7C;
    uint32_t se9_f80;
} SE_struc_9;


// Maya: the game's write end of the sound pipe (a variable of septerra.exe)
#define hWritePipe (*(PTR32(void) *)(uintptr_t)0x4F11E0)

uint32_t SoundEngine_Counter;

#include <atomic>
#include <chrono>
#include <thread>
#include "host.h"

// Maya: the sound engine's 20 ms timer, on a host thread. It stops while the game is
// paused (Maya's menu is open), so the sound engine does not run ahead.
static std::thread se_timer_thread;
static std::atomic<bool> se_timer_stop{false};

static void SE_timer_main(void)
{
    int32_t PipeValue = 3;
    uint32_t NumberOfBytesWritten;
    auto next = std::chrono::steady_clock::now();

    SoundEngine_Counter = 0;
    while (!se_timer_stop.load())
    {
        next += std::chrono::milliseconds(20);
        std::this_thread::sleep_until(next);
        if (host::paused())
        {
            next = std::chrono::steady_clock::now();
            continue;
        }
        if (std::chrono::steady_clock::now() - next > std::chrono::milliseconds(200))
        {
            next = std::chrono::steady_clock::now();  // fell behind (debugger, suspend): do not catch up
        }
        SoundEngine_Counter++;
        ss_timer_lock();
        WriteFile_c(hWritePipe, &PipeValue, 4, &NumberOfBytesWritten, NULL);
        ss_timer_unlock();
    }
}

extern "C" uint32_t CCALL SoundEngine_StartTimer(void)
{
    if (se_timer_thread.joinable()) return 1;
    se_timer_stop = false;
    se_timer_thread = std::thread(SE_timer_main);
    return 1;
}

extern "C" void CCALL SoundEngine_StopTimer(uint32_t uTimerID)
{
    (void)uTimerID;
    se_timer_stop = true;
    if (se_timer_thread.joinable()) se_timer_thread.join();
}

static ssize_t SE_read_CB_4(SE_struc_4 *struc4, uint8_t *buf, ssize_t count)
{
    int32_t bytes_returned;
    uint32_t bytes_to_read;
    uint32_t bytes_read;
    int32_t bytes_to_copy;

    bytes_returned = 0;

    if (count > 0)
    {
        do
        {
            if (struc4->BufferOffset < struc4->BufferAvailable)
            {
                bytes_to_copy = struc4->BufferAvailable - struc4->BufferOffset;
                if (bytes_to_copy >= count)
                {
                    bytes_to_copy = (int32_t)count;
                }

                memcpy(&(buf[bytes_returned]), &(struc4->BufferPtr[struc4->BufferOffset]), bytes_to_copy);

                count -= bytes_to_copy;
                bytes_returned += bytes_to_copy;
                struc4->BufferOffset += bytes_to_copy;
            }

            if (count <= 0) break;

            RecordSeek(struc4->RecordHandle, struc4->RecordOffset + 16, 0);

            bytes_to_read = 1024;
            if (struc4->RecordOffset + 1024 > struc4->RecordSize_16)
            {
                bytes_to_read = (struc4->RecordSize_16 - struc4->RecordOffset < 0) ? 0 : struc4->RecordSize_16 - struc4->RecordOffset;
            }

            bytes_read = RecordRead(struc4->RecordHandle, struc4->BufferPtr, bytes_to_read);

            struc4->BufferOffset = 0;
            struc4->RecordOffset += bytes_read;
            struc4->BufferAvailable = bytes_read;
        }
        while (bytes_read != 0);
    }

    return bytes_returned;
}

static off_t SE_lseek_CB_4(SE_struc_4 *struc4, off_t offset, int whence)
{
    uint32_t bytes_to_read;
    uint32_t bytes_read;

    switch (whence)
    {
        case SEEK_SET:
            break;
        case SEEK_CUR:
            offset += struc4->RecordOffset;
            if (struc4->BufferOffset < struc4->BufferAvailable)
            {
                offset -= struc4->BufferAvailable - struc4->BufferOffset;
            }
            break;
        case SEEK_END:
            offset += struc4->RecordSize_16;
            break;
        default:
            return -1;
    }

    if (offset < 0) offset = 0;
    else if (offset > struc4->RecordSize_16) offset = struc4->RecordSize_16;

    if ((offset < struc4->RecordOffset - 1024) || (offset >= struc4->RecordOffset))
    {
        struc4->RecordOffset = offset;

        bytes_to_read = 1024;
        if (offset + 1024 > struc4->RecordSize_16)
        {
            bytes_to_read = (struc4->RecordSize_16 - offset < 0) ? 0 : struc4->RecordSize_16 - offset;
        }

        RecordSeek(struc4->RecordHandle, offset + 16, 0);
        bytes_read = RecordRead(struc4->RecordHandle, struc4->BufferPtr, bytes_to_read);
        struc4->BufferOffset = 0;
        struc4->RecordOffset += bytes_read;
        struc4->BufferAvailable = bytes_read;
    }
    else
    {
        struc4->BufferOffset = offset - (struc4->RecordOffset - 1024);
    }

    return offset;
}

// sub_468130
void CCALL SoundEngine_DecodeMP3Stream(struct _SE_struc_4 *struc4)
{
    uint32_t record_size;
    void *stream;

    record_size = struc4->RecordSize;

    struc4->BufferPtr = (uint8_t *) x86_malloc(1024);
    struc4->RecordOffset = 0;
    struc4->BufferOffset = 0;
    struc4->BufferAvailable = 0;

    stream = ASI_stream_open_mpg123(struc4, (ssize_t (*)(void *, void *, size_t)) &SE_read_CB_4, (off_t (*)(void *, off_t,  int)) &SE_lseek_CB_4);
    ASI_stream_process_c(stream, struc4->RecordData, record_size);
    ASI_stream_close_c(stream);

    x86_free(struc4->BufferPtr);
    struc4->BufferPtr = nullptr;
}


static ssize_t SE_read_CB_9(SE_struc_9 *struc9, uint8_t *buf, ssize_t count)
{
    int32_t RecordHandle;
    int32_t RecordSize_16;
    uint32_t bytes_to_read;
    uint32_t bytes_read;
    int32_t bytes_to_copy;
    int32_t bytes_returned;

    bytes_returned = 0;
    RecordHandle = struc9->data9_4->RecordHandle;
    RecordSize_16 = struc9->data9_4->RecordSize_16;

    if ( count > 0 )
    {
        do
        {
            if (struc9->BufferOffset < struc9->BufferAvailable)
            {
                bytes_to_copy = struc9->BufferAvailable - struc9->BufferOffset;
                if (bytes_to_copy >= count)
                {
                    bytes_to_copy = (int32_t)count;
                }
                count -= bytes_to_copy;

                memcpy(&(buf[bytes_returned]), &(struc9->BufferPtr[struc9->BufferOffset]), bytes_to_copy);

                bytes_returned += bytes_to_copy;
                struc9->BufferOffset += bytes_to_copy;
            }

            if (count <= 0) break;

            bytes_to_read = 1024;
            if (struc9->RecordOffset + 1024 > RecordSize_16)
            {
                if (RecordSize_16 - struc9->RecordOffset <= 0) break;
                bytes_to_read = RecordSize_16 - struc9->RecordOffset;
            }

            RecordSeek(RecordHandle, struc9->RecordOffset + 16, 0);
            bytes_read = RecordRead(RecordHandle, struc9->BufferPtr, bytes_to_read);

            struc9->BufferOffset = 0;
            struc9->RecordOffset += bytes_read;
            struc9->BufferAvailable = bytes_read;
        }
        while (bytes_read != 0);
    }

    return bytes_returned;
}

static off_t SE_lseek_CB_9(SE_struc_9 *struc9, off_t offset, int whence)
{
    int32_t RecordHandle;
    int32_t RecordSize_16;
    uint32_t bytes_to_read;
    uint32_t bytes_read;

    RecordHandle = struc9->data9_4->RecordHandle;
    RecordSize_16 = struc9->data9_4->RecordSize_16;

    switch (whence)
    {
        case SEEK_SET:
            break;
        case SEEK_CUR:
            offset += struc9->RecordOffset;
            if (struc9->BufferOffset < struc9->BufferAvailable)
            {
                offset -= struc9->BufferAvailable - struc9->BufferOffset;
            }
            break;
        case SEEK_END:
            offset += RecordSize_16;
            break;
        default:
            return -1;
    }

    if (offset < 0) offset = 0;
    else if (offset > RecordSize_16) offset = RecordSize_16;

    if ( offset < struc9->RecordOffset - 1024 || offset >= struc9->RecordOffset )
    {
        struc9->RecordOffset = offset;

        bytes_to_read = 1024;
        if ( offset + 1024 > RecordSize_16 )
        {
            bytes_to_read = RecordSize_16 - offset;
        }

        RecordSeek(RecordHandle, offset + 16, 0);
        bytes_read = RecordRead(RecordHandle, struc9->BufferPtr, bytes_to_read);
        struc9->BufferOffset = 0;
        struc9->RecordOffset += bytes_read;
        struc9->BufferAvailable = bytes_read;
    }
    else
    {
        struc9->BufferOffset = offset - (struc9->RecordOffset - 1024);
    }

    return offset;
}

// Maya: save states recreate the music streams with these callbacks
void SoundEngine_StreamCallbacks(void **read9, void **seek9)
{
    *read9 = (void *)&SE_read_CB_9;
    *seek9 = (void *)&SE_lseek_CB_9;
}

// sub_468D10
void CCALL SoundEngine_OpenMP3Stream(struct _SE_struc_9 *struc9)
{
    if (struc9->Stream != nullptr)
    {
        ASI_stream_close_c(struc9->Stream);
    }

    if (struc9->BufferPtr == nullptr)
    {
        struc9->BufferPtr = (uint8_t *) x86_malloc(1024);
    }

    struc9->RecordOffset = 0;
    struc9->Stream = ASI_stream_open_mpg123(struc9, (ssize_t (*)(void *, void *, size_t)) &SE_read_CB_9, (off_t (*)(void *, off_t,  int)) &SE_lseek_CB_9);
}

