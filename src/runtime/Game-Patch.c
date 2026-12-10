/**
 *
 *  Copyright (C) 2023-2026 Roman Pauer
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

#include <string.h>
#include "Game-Patch.h"
#include "Game-Config.h"
#include "host.h"

int32_t Patch_PreselectCharacters;
uint8_t Patch_IsPreselected[4];
uint32_t Patch_PreselectTime[3];
uint32_t Patch_IsBattle;

// Maya: a key press and release for the game (key is a Windows virtual key)
void CCALL Patch_PushKeyEvent(uint32_t key)
{
    host::Event e;
    e.type = host::EV_KEY;
    e.vkey = (int)key;
    e.down = true;
    host::push_event(e);
    e.down = false;
    host::push_event(e);
}
