/*
 *  Threadpool
 *
 *  Create and manage a threadpool.
 *  Copyright (C) 2016-2026 JPSDR
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2.1 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library. If not, see
 *  <https://www.gnu.org/licenses/>.
 *
 *  SPDX-License-Identifier: LGPL-2.1-or-later
 */


#ifndef __ThreadPoolDef_H__
#define __ThreadPoolDef_H__

#include <stdint.h>

//Windows 10 and Windows 7 specific features code path
/*
Create in the solution a specific project configuration where you put it (or not)
BUILD_FOR_WINDOWS10 in Project->Properties->C/C++->Preprocessor->Preprocessor definitions
BUILD_FOR_WINDOWS7 in Project->Properties->C/C++->Preprocessor->Preprocessor definitions
*/
//#define BUILD_FOR_WINDOWS10
//#define BUILD_FOR_WINDOWS7

#if defined(BUILD_FOR_WINDOWS10)
#define THREADPOOL_WINDOWS10
#endif

#if (defined(BUILD_FOR_WINDOWS10) || defined(BUILD_FOR_WINDOWS7)) && defined(_WIN64)
#define ARCH_CPU_WINDOWS7
#endif

#define MAX_MT_THREADS 128  // Maximum possible 255
#define MAX_THREAD_POOL 64  // Maximum possible 127

typedef void (*ThreadPoolFunction)(void *ptr);

enum ThreadLevelName {NoneThreadLevel,IdleThreadLevel,LowestThreadLevel,BelowThreadLevel,
	NormalThreadLevel,AboveThreadLevel,HighestThreadLevel,CriticalThreadLevel};

typedef struct _Public_MT_Data_Thread
{
	ThreadPoolFunction pFunc;
	void *pClass;
	uint8_t f_process,thread_Id;
	void *pData;
} Public_MT_Data_Thread;


#endif // __ThreadPoolDef_H__
