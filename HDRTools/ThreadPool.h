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


#ifndef __ThreadPool_H__
#define __ThreadPool_H__

#include <windows.h>

#include "./ThreadPoolDef.h"

#define THREADPOOL_VERSION "ThreadPool 2.0.0"

#ifdef ARCH_CPU_WINDOWS7
    #define MAX_PHYSICAL_CORES 1024
    #define MAX_PROCESSOR_GROUPS 64
#else
    #define MAX_PHYSICAL_CORES 64
#endif

#ifdef THREADPOOL_WINDOWS10
typedef struct _MT_Data_Thread
{
    Public_MT_Data_Thread *MTData;

    volatile LONG f_process;
    volatile LONG *JobsRemaining;
	volatile LONG *WorkerError;

    uint8_t thread_Id;
    bool iError;
} MT_Data_Thread;
#else
typedef struct _MT_Data_Thread
{
    Public_MT_Data_Thread *MTData;

    uint8_t f_process;
    HANDLE nextJob,jobFinished;

    uint8_t thread_Id;
    bool iError;
} MT_Data_Thread;
#endif


#ifdef ARCH_CPU_WINDOWS7
typedef struct _Arch_CPU
{
    uint16_t NbPhysCore,NbLogicCPU;
    uint16_t NbGroups;
    uint8_t NbHT[MAX_PHYSICAL_CORES];
    GROUP_AFFINITY ProcMask[MAX_PHYSICAL_CORES];
    KAFFINITY FullMask[MAX_PROCESSOR_GROUPS];
} Arch_CPU;
#else
typedef struct _Arch_CPU
{
    uint16_t NbPhysCore,NbLogicCPU;
    uint8_t NbHT[MAX_PHYSICAL_CORES];
    ULONG_PTR ProcMask[MAX_PHYSICAL_CORES];
    ULONG_PTR FullMask;
} Arch_CPU;
#endif


class ThreadPool
{
	public :
	ThreadPool(void);
	virtual ~ThreadPool();

	protected :

	Arch_CPU CPU;

	public :

	uint8_t GetThreadNumber(uint8_t thread_number,bool logical);
	bool AllocateThreads(uint8_t thread_number,uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,
		bool SetAffinity,bool sleep,ThreadLevelName priority);
	bool AllocateThreads(uint8_t thread_number,uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,
		bool SetAffinity,bool sleep)
		{return(AllocateThreads(thread_number,offset_core,offset_ht,UseMaxPhysCore,SetAffinity,sleep,NormalThreadLevel));}
	bool DeAllocateThreads(void);
	bool ChangeThreadsAffinity(uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,bool SetAffinity);
	bool ChangeThreadsLevel(ThreadLevelName priority);
	bool RequestThreadPool(uint8_t thread_number,Public_MT_Data_Thread *Data,ThreadLevelName priority);
	bool RequestThreadPool(uint8_t thread_number,Public_MT_Data_Thread *Data)
		{return(RequestThreadPool(thread_number,Data,NoneThreadLevel));}
	bool ReleaseThreadPool(bool sleep);
	bool StartThreads(void);
	bool WaitThreadsEnd(void);
	bool GetThreadPoolStatus(void) {return(Status_Ok);}
	uint8_t GetCurrentThreadAllocated(void) {return(CurrentThreadsAllocated);}
	uint8_t GetCurrentThreadUsed(void) {return(CurrentThreadsUsed);}
	uint16_t GetLogicalCPUNumber(void) {return(CPU.NbLogicCPU);}
	uint16_t GetPhysicalCoreNumber(void) {return(CPU.NbPhysCore);}

	protected :

	MT_Data_Thread MT_Thread[MAX_MT_THREADS];
	
#ifdef THREADPOOL_WINDOWS10
    volatile LONG JobsRemaining;
	volatile LONG WorkerError;
#else
    HANDLE nextJob[MAX_MT_THREADS],jobFinished[MAX_MT_THREADS];
#endif
	HANDLE thds[MAX_MT_THREADS];
	DWORD tids[MAX_MT_THREADS];
#ifdef ARCH_CPU_WINDOWS7
    GROUP_AFFINITY ThreadMask[MAX_MT_THREADS];
#else
    ULONG_PTR ThreadMask[MAX_MT_THREADS];
#endif
#ifndef THREADPOOL_WINDOWS10
    bool ThreadSleep[MAX_MT_THREADS];
#endif
	int CurrentThreadPriority[MAX_MT_THREADS];
	ThreadLevelName nPriority;

	bool Status_Ok;
	uint8_t TotalThreadsRequested,CurrentThreadsAllocated,CurrentThreadsUsed;
	
	void FreeThreadPool(void);
	void DestroyThreadPool(void);
	bool CreateThreadPool(uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,bool SetAffinity,
		bool sleep,ThreadLevelName priority);
	bool SetThreadAffinity(uint8_t idx,bool SetAffinity);

	private :

	static DWORD WINAPI StaticThreadpool(LPVOID lpParam);

	ThreadPool (const ThreadPool &other);
	ThreadPool& operator = (const ThreadPool &other);
	bool operator == (const ThreadPool &other) const;
	bool operator != (const ThreadPool &other) const;
};

#endif // __ThreadPool_H__
