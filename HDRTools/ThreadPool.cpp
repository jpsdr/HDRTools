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


// ThreadPoolDLL.cpp : Define the exported functions for using with the threadpool.
// Kind of API.

#include "./ThreadPool.h"

#ifdef THREADPOOL_WINDOWS10
#pragma comment(lib,"Synchronization.lib")
#endif

#define myfree(ptr) if (ptr!=nullptr) { free(ptr); ptr=nullptr;}
#define myCloseHandle(ptr) if (ptr!=nullptr) { CloseHandle(ptr); ptr=nullptr;}

#define UndefineThreadPriority -255

static const int TabThreadLevel[8]={UndefineThreadPriority,THREAD_PRIORITY_IDLE,THREAD_PRIORITY_LOWEST,
	THREAD_PRIORITY_BELOW_NORMAL,THREAD_PRIORITY_NORMAL,THREAD_PRIORITY_ABOVE_NORMAL,
	THREAD_PRIORITY_HIGHEST,THREAD_PRIORITY_TIME_CRITICAL};


// Helper function to count set bits in the processor mask.
static uint8_t CountSetBits(ULONG_PTR bitMask)
{
    DWORD LSHIFT = sizeof(ULONG_PTR)*8 - 1;
    uint8_t bitSetCount = 0;
    ULONG_PTR bitTest = (ULONG_PTR)1 << LSHIFT;    
    DWORD i;
    
    for (i = 0; i <= LSHIFT; ++i)
    {
        bitSetCount += ((bitMask & bitTest)?1:0);
        bitTest/=2;
    }

    return bitSetCount;
}


#ifdef ARCH_CPU_WINDOWS7
static void Get_CPU_Info(Arch_CPU& cpu)
{
    bool done=false;
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX buffer=nullptr;
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX ptr=nullptr;
    DWORD returnLength=0;
    uint16_t logicalProcessorCount=0;
    uint16_t processorCoreCount=0;
    DWORD byteOffset=0;

    cpu.NbLogicCPU=0;
    cpu.NbPhysCore=0;
    cpu.NbGroups=0;
    memset(cpu.FullMask,0,sizeof(cpu.FullMask));

    const WORD nbGroups=GetActiveProcessorGroupCount();

    if ((nbGroups==0) || (nbGroups>MAX_PROCESSOR_GROUPS))
        return;

    while (!done)
    {
        BOOL rc=GetLogicalProcessorInformationEx(
            RelationProcessorCore,buffer,&returnLength);

        if (rc==FALSE)
        {
            if (GetLastError()==ERROR_INSUFFICIENT_BUFFER)
            {
                myfree(buffer);
                buffer=(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)malloc(returnLength);
                if (buffer==nullptr) return;
            }
            else
            {
                myfree(buffer);
                return;
            }
        }
        else done=true;
    }

    while (byteOffset<returnLength)
    {
        ptr=(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)((uint8_t *)buffer+byteOffset);
        if (ptr->Relationship==RelationProcessorCore)
        {
            if ((processorCoreCount>=MAX_PHYSICAL_CORES) || (ptr->Processor.GroupCount!=1))
            {
                free(buffer);
                return;
            }

            const GROUP_AFFINITY& affinity=ptr->Processor.GroupMask[0];

            if ((affinity.Group>=nbGroups) || (affinity.Mask==0))
            {
                free(buffer);
                return;
            }
            cpu.NbHT[processorCoreCount]=CountSetBits(affinity.Mask);
            logicalProcessorCount+=cpu.NbHT[processorCoreCount];
            cpu.ProcMask[processorCoreCount]=affinity;
            cpu.FullMask[affinity.Group]|=affinity.Mask;

            processorCoreCount++;
        }
        byteOffset+=ptr->Size;
    }

    free(buffer);
    cpu.NbPhysCore=processorCoreCount;
    cpu.NbLogicCPU=logicalProcessorCount;
    cpu.NbGroups=nbGroups;
}
#else
static void Get_CPU_Info(Arch_CPU& cpu)
{
    bool done = false;
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION buffer=nullptr;
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION ptr=nullptr;
    DWORD returnLength=0;
    uint16_t logicalProcessorCount=0;
    uint16_t processorCoreCount=0;
    DWORD byteOffset=0;

	cpu.NbLogicCPU=0;
	cpu.NbPhysCore=0;
	cpu.FullMask=0;

    while (!done)
    {
        BOOL rc=GetLogicalProcessorInformation(buffer,&returnLength);

        if (rc==FALSE) 
        {
            if (GetLastError()==ERROR_INSUFFICIENT_BUFFER) 
            {
                myfree(buffer);
                buffer=(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION)malloc(returnLength);

                if (buffer==nullptr) return;
            } 
            else
			{
				myfree(buffer);
				return;
			}
        } 
        else done=true;
    }

    ptr=buffer;

    while ((processorCoreCount<MAX_PHYSICAL_CORES) && ((byteOffset+sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION))<=returnLength))
    {
        switch (ptr->Relationship) 
        {
			case RelationProcessorCore :
	            // A hyperthreaded core supplies more than one logical processor.
				cpu.NbHT[processorCoreCount]=CountSetBits(ptr->ProcessorMask);
		        logicalProcessorCount+=cpu.NbHT[processorCoreCount];
				cpu.ProcMask[processorCoreCount++]=ptr->ProcessorMask;
				cpu.FullMask|=ptr->ProcessorMask;
			    break;
			default : break;
        }
        byteOffset+=sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);
        ptr++;
    }
	free(buffer);

	cpu.NbPhysCore=processorCoreCount;
	cpu.NbLogicCPU=logicalProcessorCount;
}
#endif


static ULONG_PTR GetCPUMask(ULONG_PTR bitMask, uint16_t CPU_Nb)
{
    uint8_t LSHIFT=sizeof(ULONG_PTR)*8-1;
    uint8_t i=0,bitSetCount=0;
    ULONG_PTR bitTest=1;    

	CPU_Nb++;
	while (i<=LSHIFT)
	{
		if ((bitMask & bitTest)!=0) bitSetCount++;
		if (bitSetCount==CPU_Nb) return(bitTest);
		else
		{
			i++;
			bitTest<<=1;
		}
	}
	return(0);
}


#ifdef ARCH_CPU_WINDOWS7
static void CreateThreadsMasks(const Arch_CPU &cpu,GROUP_AFFINITY *TabMask,uint8_t NbThread,uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore)
{
    if (NbThread==0) return;

    memset(TabMask,0,NbThread*sizeof(GROUP_AFFINITY));

    if ((cpu.NbLogicCPU==0) || (cpu.NbPhysCore==0)) return;

    const uint16_t iNbThread=(uint16_t)NbThread;

    uint16_t i_cpu=offset_core%cpu.NbPhysCore;
    uint16_t i_ht=offset_ht%cpu.NbHT[i_cpu];
    uint16_t current_thread=0;
    uint16_t nb_cpu=0;

    if ((cpu.NbPhysCore==cpu.NbLogicCPU) || UseMaxPhysCore)
    {
        while (iNbThread>current_thread)
        {
            uint16_t Nb_Core_Th=iNbThread/cpu.NbPhysCore+(((iNbThread%cpu.NbPhysCore)>nb_cpu) ? 1:0);

            for (uint16_t i=0; i<Nb_Core_Th; i++)
            {
                TabMask[current_thread].Group=cpu.ProcMask[i_cpu].Group;
                TabMask[current_thread].Mask=GetCPUMask(cpu.ProcMask[i_cpu].Mask,(i+i_ht)%cpu.NbHT[i_cpu]);
                current_thread++;
            }

            nb_cpu++;
            i_cpu=(i_cpu+1)%cpu.NbPhysCore;
        }
    }
    else
    {
        while (iNbThread>current_thread)
        {
            uint16_t Nb_Core_Th=iNbThread/cpu.NbPhysCore+(((iNbThread%cpu.NbPhysCore)>nb_cpu) ? 1:0);

            Nb_Core_Th=(Nb_Core_Th<(cpu.NbHT[i_cpu]-i_ht)) ? (cpu.NbHT[i_cpu]-i_ht):Nb_Core_Th;
            Nb_Core_Th=(Nb_Core_Th<=(iNbThread-current_thread)) ? Nb_Core_Th:(iNbThread-current_thread);

            for (uint16_t i=0; i<Nb_Core_Th; i++)
            {
                TabMask[current_thread].Group=cpu.ProcMask[i_cpu].Group;
                TabMask[current_thread].Mask=GetCPUMask(cpu.ProcMask[i_cpu].Mask,(i+i_ht)%cpu.NbHT[i_cpu]);
                current_thread++;
            }

            i_cpu=(i_cpu+1)%cpu.NbPhysCore;
            nb_cpu++;
            i_ht=0;
        }
    }
}
#else
static void CreateThreadsMasks(const Arch_CPU &cpu, ULONG_PTR *TabMask,uint8_t NbThread,uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore)
{
	if (NbThread==0) return;

	memset(TabMask,0,NbThread*sizeof(ULONG_PTR));

	if ((cpu.NbLogicCPU==0) || (cpu.NbPhysCore==0)) return;
	
	const uint16_t iNbThread=(uint16_t)NbThread;

	uint16_t i_cpu=offset_core%cpu.NbPhysCore;
	uint16_t i_ht=(uint16_t)offset_ht % (uint16_t)cpu.NbHT[i_cpu];
	uint16_t current_thread=0;
	uint16_t nb_cpu=0;

	if (cpu.NbPhysCore==cpu.NbLogicCPU)
	{
		while (iNbThread>current_thread)
		{
			uint16_t Nb_Core_Th=iNbThread/cpu.NbPhysCore+( ((iNbThread%cpu.NbPhysCore)>nb_cpu) ? 1:0 );

			for(uint16_t i=0; i<Nb_Core_Th; i++)
				TabMask[current_thread++]=GetCPUMask(cpu.ProcMask[i_cpu],0);

			nb_cpu++;
			i_cpu=(i_cpu+1)%cpu.NbPhysCore;
		}
	}
	else
	{
		if (UseMaxPhysCore)
		{
			if (iNbThread>cpu.NbPhysCore)
			{
				while (iNbThread>current_thread)
				{
					uint16_t Nb_Core_Th=iNbThread/cpu.NbPhysCore+( ((iNbThread%cpu.NbPhysCore)>nb_cpu) ? 1:0 );

					for(uint16_t i=0; i<Nb_Core_Th; i++)
						TabMask[current_thread++]=GetCPUMask(cpu.ProcMask[i_cpu],(i+i_ht)%(uint16_t)cpu.NbHT[i_cpu]);

					nb_cpu++;
					i_cpu=(i_cpu+1)%cpu.NbPhysCore;
				}
			}
			else
			{
				while (iNbThread>current_thread)
				{
					TabMask[current_thread++]=GetCPUMask(cpu.ProcMask[i_cpu],i_ht);
					i_cpu=(i_cpu+1)%cpu.NbPhysCore;
				}
			}
		}
		else
		{
			while (iNbThread>current_thread)
			{
				uint16_t Nb_Core_Th=iNbThread/cpu.NbPhysCore+( ((iNbThread%cpu.NbPhysCore)>nb_cpu) ? 1:0 );

				Nb_Core_Th=(Nb_Core_Th<((uint16_t)cpu.NbHT[i_cpu]-i_ht)) ? ((uint16_t)cpu.NbHT[i_cpu]-i_ht):Nb_Core_Th;
				Nb_Core_Th=(Nb_Core_Th<=(iNbThread-current_thread)) ? Nb_Core_Th:(iNbThread-current_thread);

				for (uint16_t i=0; i<Nb_Core_Th; i++)
					TabMask[current_thread++]=GetCPUMask(cpu.ProcMask[i_cpu],i+i_ht);

				i_cpu=(i_cpu+1)%cpu.NbPhysCore;
				nb_cpu++;
				i_ht=0;
			}
		}
	}
}
#endif


#ifdef THREADPOOL_WINDOWS10
DWORD WINAPI ThreadPool::StaticThreadpool(LPVOID lpParam)
{
    MT_Data_Thread *data=(MT_Data_Thread *)lpParam;

    data->iError=false;
    LONG process;
    const LONG idle=0;

    while (!data->iError)
    {
        while ((process=InterlockedCompareExchange(&data->f_process,0,0))==0)
        {
            if (WaitOnAddress(&data->f_process,(PVOID)&idle,sizeof(LONG),INFINITE)==FALSE)
            {
                data->iError=true;
                break;
            }
        }
        if (data->iError)
        {
			InterlockedExchange(data->WorkerError,1);
            process=InterlockedExchange(&data->f_process,254);

            if (process==1)
            {
                if (InterlockedDecrement(data->JobsRemaining)==0)
                    WakeByAddressSingle((PVOID)data->JobsRemaining);
            }
        }
        else
        {
            switch (process)
            {
                case 1 :
                    if (data->MTData!=nullptr)
                    {
                        data->MTData->thread_Id=data->thread_Id;
                        if (data->MTData->pFunc!=nullptr)
                            data->MTData->pFunc(data->MTData);
                    }
                    break;
                case 255 : return(0); break;
                default : break;
            }

            InterlockedExchange(&data->f_process,0);

            if (InterlockedDecrement(data->JobsRemaining)==0)
                WakeByAddressSingle((PVOID)data->JobsRemaining);
        }
    }
    return(-1);
}
#else
DWORD WINAPI ThreadPool::StaticThreadpool(LPVOID lpParam)
{
    MT_Data_Thread *data=(MT_Data_Thread *)lpParam;

    data->iError=false;
	while (!data->iError)
	{
		data->iError=(WaitForSingleObject(data->nextJob,INFINITE)==WAIT_FAILED);
		if (!data->iError)
		{
			switch (data->f_process)
			{
				case 1 :
					if (data->MTData!=nullptr)
					{
						data->MTData->thread_Id=data->thread_Id;
						if (data->MTData->pFunc!=nullptr) data->MTData->pFunc(data->MTData);
					}
					break;
				case 255 : return(0); break;
				default : break;
			}
			data->iError=(ResetEvent(data->nextJob)==FALSE);
		}
		data->iError=(SetEvent(data->jobFinished)==FALSE) || data->iError;
	}
    return(-1);
}
#endif


#ifdef THREADPOOL_WINDOWS10
ThreadPool::ThreadPool(void): Status_Ok(true)
{
    JobsRemaining=0;
	WorkerError=0;
    for (int16_t i=0; i<MAX_MT_THREADS; i++)
    {
        MT_Thread[i].MTData=nullptr;
        MT_Thread[i].f_process=0;
        MT_Thread[i].thread_Id=(uint8_t)i;
        MT_Thread[i].JobsRemaining=&JobsRemaining;
		MT_Thread[i].WorkerError=&WorkerError;
        thds[i]=nullptr;
        tids[i]=0;
		memset(&ThreadMask[i],0,sizeof(ThreadMask[i]));
        CurrentThreadPriority[i]=UndefineThreadPriority;
    }
    nPriority=NormalThreadLevel;
    TotalThreadsRequested=0;
    CurrentThreadsAllocated=0;
    CurrentThreadsUsed=0;

    Get_CPU_Info(CPU);
    Status_Ok=!(((CPU.NbLogicCPU==0) || (CPU.NbPhysCore==0)));
}
#else
ThreadPool::ThreadPool(void): Status_Ok(true)
{
    for (int16_t i=0; i<MAX_MT_THREADS; i++)
    {
        MT_Thread[i].MTData=nullptr;
        MT_Thread[i].f_process=0;
        MT_Thread[i].thread_Id=(uint8_t)i;
        jobFinished[i]=nullptr;
        nextJob[i]=nullptr;
        MT_Thread[i].jobFinished=nullptr;
        MT_Thread[i].nextJob=nullptr;
        ThreadSleep[i]=true;
        thds[i]=nullptr;
        tids[i]=0;
		memset(&ThreadMask[i],0,sizeof(ThreadMask[i]));
        CurrentThreadPriority[i]=UndefineThreadPriority;
    }
    nPriority=NormalThreadLevel;
    TotalThreadsRequested=0;
    CurrentThreadsAllocated=0;
    CurrentThreadsUsed=0;

    Get_CPU_Info(CPU);
    Status_Ok=!(((CPU.NbLogicCPU==0) || (CPU.NbPhysCore==0)));
}
#endif


#ifdef THREADPOOL_WINDOWS10
void ThreadPool::FreeThreadPool(void) 
{
	int16_t i;

	if (TotalThreadsRequested>0)
	{
		const int nPr=TabThreadLevel[AboveThreadLevel];

		for (i=TotalThreadsRequested-1; i>=0; i--)
		{
			if (thds[i]!=nullptr)
			{
				if (CurrentThreadPriority[i]<nPr) SetThreadPriority(thds[i],nPr);
				InterlockedExchange(&MT_Thread[i].f_process,255);
				WakeByAddressSingle((PVOID)&MT_Thread[i].f_process);
				if (WaitForSingleObject(thds[i],INFINITE)==WAIT_FAILED) TerminateThread(thds[i],0); // Last resort: wait itself failed.
				myCloseHandle(thds[i]);
				MT_Thread[i].f_process=0;
				MT_Thread[i].MTData=nullptr;
				CurrentThreadPriority[i]=UndefineThreadPriority;
			}
		}
	}

	nPriority=NormalThreadLevel;
	TotalThreadsRequested=0;
	CurrentThreadsAllocated=0;
	CurrentThreadsUsed=0;
    JobsRemaining=0;
	WorkerError=0;
}
#else
void ThreadPool::FreeThreadPool(void) 
{
	int16_t i;

	if (TotalThreadsRequested>0)
	{
		const int nPr=TabThreadLevel[AboveThreadLevel];

		for (i=TotalThreadsRequested-1; i>=0; i--)
		{
			if (thds[i]!=nullptr)
			{
				if (CurrentThreadPriority[i]<nPr) SetThreadPriority(thds[i],nPr);
				if (ThreadSleep[i]) ResumeThread(thds[i]);
				MT_Thread[i].f_process=255;
				SetEvent(nextJob[i]);
				if (WaitForSingleObject(thds[i],INFINITE)==WAIT_FAILED) TerminateThread(thds[i],0); // Last resort: wait itself failed.
				myCloseHandle(thds[i]);
				MT_Thread[i].f_process=0;
				MT_Thread[i].MTData=nullptr;
				MT_Thread[i].jobFinished=nullptr;
				MT_Thread[i].nextJob=nullptr;
				ThreadSleep[i]=true;
				CurrentThreadPriority[i]=UndefineThreadPriority;
			}
		}
		for (i=TotalThreadsRequested-1; i>=0; i--)
		{
			myCloseHandle(nextJob[i]);
			myCloseHandle(jobFinished[i]);
		}
	}

	nPriority=NormalThreadLevel;
	TotalThreadsRequested=0;
	CurrentThreadsAllocated=0;
	CurrentThreadsUsed=0;
}
#endif


/*
This function is called by the destructor only, meaning there
is a high probability being in an "unload DLL" stage when this
function is called.
In normal usage, threads should have been exited "properly"
before by a FreeThreadPool call, and this function should
do nothing. But, if unfortunately it's not the case, this
function will clean-up the remaining threads in the "hard" way,
the "proper" way not being possible anymore if we are in
an "unload DLL" stage.
*/
void ThreadPool::DestroyThreadPool(void)
{
    if (TotalThreadsRequested>0)
    {
        for (int16_t i=TotalThreadsRequested-1; i>=0; i--)
        {
            if (thds[i]!=nullptr)
            {
                TerminateThread(thds[i],0);
                myCloseHandle(thds[i]);
            }
        }
#ifndef THREADPOOL_WINDOWS10
        for (int16_t i=TotalThreadsRequested-1; i>=0; i--)
        {
            myCloseHandle(nextJob[i]);
            myCloseHandle(jobFinished[i]);
        }
#endif
    }
}


ThreadPool::~ThreadPool()
{
	DestroyThreadPool();
}


uint8_t ThreadPool::GetThreadNumber(uint8_t thread_number,bool logical)
{
	const uint16_t nCPU=(logical) ? CPU.NbLogicCPU:CPU.NbPhysCore;

	return((thread_number==0) ? ((nCPU>MAX_MT_THREADS) ? MAX_MT_THREADS:nCPU):thread_number);
}


bool ThreadPool::AllocateThreads(uint8_t thread_number,uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,
	bool SetAffinity,bool sleep,ThreadLevelName priority)
{
	if ((!Status_Ok) || (thread_number==0) || (thread_number>MAX_MT_THREADS)) return(false);

	if (thread_number>CurrentThreadsAllocated)
	{
		TotalThreadsRequested=thread_number;
		return(CreateThreadPool(offset_core,offset_ht,UseMaxPhysCore,SetAffinity,sleep,priority));
	}

	return(Status_Ok);
}


bool ThreadPool::DeAllocateThreads(void)
{
	if (!Status_Ok) return(false);

	FreeThreadPool();

	return(true);
}


#ifdef ARCH_CPU_WINDOWS7
bool ThreadPool::SetThreadAffinity(uint8_t idx,bool SetAffinity)
{
    GROUP_AFFINITY affinity=ThreadMask[idx];

    if (!SetAffinity) affinity.Mask=CPU.FullMask[affinity.Group];
    return(SetThreadGroupAffinity(thds[idx],&affinity,nullptr)!=FALSE);
}
#else
bool ThreadPool::SetThreadAffinity(uint8_t idx,bool SetAffinity)
{
    return(SetThreadAffinityMask(thds[idx],SetAffinity?ThreadMask[idx]:CPU.FullMask)!=0);
}
#endif


bool ThreadPool::ChangeThreadsAffinity(uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,bool SetAffinity)
{
	if ((!Status_Ok) || (CurrentThreadsAllocated==0)) return(false);

	bool Result_Ok=true;

	CreateThreadsMasks(CPU,ThreadMask,TotalThreadsRequested,offset_core,offset_ht,UseMaxPhysCore);

	for(uint8_t i=0; i<CurrentThreadsAllocated; i++)
		Result_Ok=SetThreadAffinity((uint8_t)i,SetAffinity) && Result_Ok;

	return(Result_Ok);
}


bool ThreadPool::ChangeThreadsLevel(ThreadLevelName priority)
{
	if ((!Status_Ok) || (CurrentThreadsAllocated==0)) return(false);

	bool Result_Ok=true;

	if (priority!=NoneThreadLevel)
	{
		const int nPr=TabThreadLevel[priority];

		nPriority=priority;
		for (int16_t i=0; i<(int16_t)CurrentThreadsUsed; i++)
		{
			if (CurrentThreadPriority[i]!=nPr)
			{
				if (SetThreadPriority(thds[i],nPr)==FALSE) Result_Ok=false;
				else CurrentThreadPriority[i]=nPr;
			}
		}
	}

	return(Result_Ok);
}


#ifdef THREADPOOL_WINDOWS10
bool ThreadPool::CreateThreadPool(uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,
	bool SetAffinity,bool sleep,ThreadLevelName priority)
{
    (void)sleep;
	int16_t i;
	bool Result_Ok=true;

	CreateThreadsMasks(CPU,ThreadMask,TotalThreadsRequested,offset_core,offset_ht,UseMaxPhysCore);

    for(i=0; i<(int16_t)CurrentThreadsAllocated; i++)
		Result_Ok=SetThreadAffinity((uint8_t)i,SetAffinity) && Result_Ok;

	if (priority!=NoneThreadLevel) nPriority=priority;

	if (CurrentThreadsAllocated==TotalThreadsRequested) return(Result_Ok);

	const int nPr=TabThreadLevel[nPriority];

	i=(int16_t)CurrentThreadsAllocated;
	while ((i<(int16_t)TotalThreadsRequested) && Status_Ok)
	{
        thds[i]=CreateThread(NULL,0,(LPTHREAD_START_ROUTINE)StaticThreadpool,&MT_Thread[i],0,&tids[i]);
		Status_Ok=Status_Ok && (thds[i]!=nullptr);
		Result_Ok=Status_Ok && Result_Ok;
		if (Status_Ok)
		{
			Result_Ok=SetThreadAffinity((uint8_t)i,SetAffinity) && Result_Ok;
			if (SetThreadPriority(thds[i],nPr)!=FALSE) CurrentThreadPriority[i]=nPr;
			else Result_Ok=false;
		}
		i++;
	}

	if (!Status_Ok) FreeThreadPool();
	else CurrentThreadsAllocated=TotalThreadsRequested;

	return(Result_Ok);
}
#else
bool ThreadPool::CreateThreadPool(uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,
	bool SetAffinity,bool sleep,ThreadLevelName priority)
{
	int16_t i;
	bool Result_Ok=true;

	CreateThreadsMasks(CPU,ThreadMask,TotalThreadsRequested,offset_core,offset_ht,UseMaxPhysCore);

	if (sleep)
	{
		for(i=0; i<(int16_t)CurrentThreadsAllocated; i++)
		{
			Result_Ok=SetThreadAffinity((uint8_t)i,SetAffinity) && Result_Ok;
			if (!ThreadSleep[i])
			{
				if (SuspendThread(thds[i])==(DWORD)-1) Result_Ok=false;
				else ThreadSleep[i]=true;
			}
		}
	}
	else
	{
		for(i=0; i<(int16_t)CurrentThreadsAllocated; i++)
		{
			Result_Ok=SetThreadAffinity((uint8_t)i,SetAffinity) && Result_Ok;
			if (ThreadSleep[i])
			{
				if (ResumeThread(thds[i])==(DWORD)-1) Result_Ok=false;
				else ThreadSleep[i]=false;
			}
		}
	}

	if (priority!=NoneThreadLevel) nPriority=priority;

	if (CurrentThreadsAllocated==TotalThreadsRequested) return(Result_Ok);

	i=(int16_t)CurrentThreadsAllocated;
	while ((i<(int16_t)TotalThreadsRequested) && Status_Ok)
	{
		jobFinished[i]=CreateEvent(NULL,TRUE,TRUE,NULL);
		nextJob[i]=CreateEvent(NULL,TRUE,FALSE,NULL);
		MT_Thread[i].jobFinished=jobFinished[i];
		MT_Thread[i].nextJob=nextJob[i];
		Status_Ok=Status_Ok && ((MT_Thread[i].jobFinished!=nullptr) && (MT_Thread[i].nextJob!=nullptr));
		i++;
	}
	if (!Status_Ok)
	{
		FreeThreadPool();
		return(false);
	}

	const int nPr=TabThreadLevel[nPriority];

	i=(int16_t)CurrentThreadsAllocated;
	while ((i<(int16_t)TotalThreadsRequested) && Status_Ok)
	{
        thds[i]=CreateThread(NULL,0,(LPTHREAD_START_ROUTINE)StaticThreadpool,&MT_Thread[i],CREATE_SUSPENDED,&tids[i]);
		Status_Ok=Status_Ok && (thds[i]!=nullptr);
		Result_Ok=Status_Ok && Result_Ok;
		if (Status_Ok)
		{
			Result_Ok=SetThreadAffinity((uint8_t)i,SetAffinity) && Result_Ok;
			if (SetThreadPriority(thds[i],nPr)!=FALSE) CurrentThreadPriority[i]=nPr;
			else Result_Ok=false;
			if (!sleep)
			{
				if (ResumeThread(thds[i])==(DWORD)-1) Result_Ok=false;
				else ThreadSleep[i]=false;
			}
		}
		i++;
	}

	if (!Status_Ok) FreeThreadPool();
	else CurrentThreadsAllocated=TotalThreadsRequested;

	return(Result_Ok);
}
#endif	


bool ThreadPool::RequestThreadPool(uint8_t thread_number,Public_MT_Data_Thread *Data,ThreadLevelName priority)
{
	if ((!Status_Ok) || (thread_number>CurrentThreadsAllocated)) return(false);
	
	const int nPr=TabThreadLevel[(priority!=NoneThreadLevel)?priority:nPriority];
	bool Result_Ok=true;

	for(uint8_t i=0; i<thread_number; i++)
	{
		MT_Thread[i].MTData=Data+i;
		if (CurrentThreadPriority[i]!=nPr)
		{
			if (SetThreadPriority(thds[i],nPr)==FALSE) Result_Ok=false;
			else CurrentThreadPriority[i]=nPr;
		}
#ifndef THREADPOOL_WINDOWS10
		if (ThreadSleep[i])
		{
			if (ResumeThread(thds[i])==(DWORD)-1) Result_Ok=false;
			else ThreadSleep[i]=false;
		}
#endif
	}
	
	CurrentThreadsUsed=thread_number;

	return(Result_Ok);
}


#ifdef THREADPOOL_WINDOWS10
bool ThreadPool::ReleaseThreadPool(bool sleep)
{
	(void)sleep;
	if (!Status_Ok) return(false);

	if (CurrentThreadsUsed>0)
	{
		for(uint8_t i=0; i<CurrentThreadsUsed; i++)
		{
			MT_Thread[i].MTData=nullptr;
		}
		CurrentThreadsUsed=0;
	}

	return(true);
}
#else
bool ThreadPool::ReleaseThreadPool(bool sleep)
{
	if (!Status_Ok) return(false);

	bool Result_Ok=true;

	if (CurrentThreadsUsed>0)
	{
		for(uint8_t i=0; i<CurrentThreadsUsed; i++)
		{
			if (sleep)
			{
				if (SuspendThread(thds[i])==(DWORD)-1) Result_Ok=false;
				else ThreadSleep[i]=true;
			}
			MT_Thread[i].MTData=nullptr;
		}
		CurrentThreadsUsed=0;
	}

	return(Result_Ok);
}
#endif


#ifdef THREADPOOL_WINDOWS10
bool ThreadPool::StartThreads(void)
{
    if ((!Status_Ok) || (CurrentThreadsUsed==0)) return(false);

    if (InterlockedCompareExchange(&WorkerError,0,0)!=0)
        return(false);

    bool Result_Ok=true;

    InterlockedExchange(&JobsRemaining,(LONG)CurrentThreadsUsed);

    for(uint8_t i=0; i<CurrentThreadsUsed; i++)
    {
        if (InterlockedCompareExchange(&MT_Thread[i].f_process,1,0)==0)
        {
            WakeByAddressSingle((PVOID)&MT_Thread[i].f_process);
        }
        else
        {
            Result_Ok=false;

            if (InterlockedDecrement(&JobsRemaining)==0)
                WakeByAddressSingle((PVOID)&JobsRemaining);
        }
    }

    return(Result_Ok);
}
#else
bool ThreadPool::StartThreads(void)
{
    if ((!Status_Ok) || (CurrentThreadsUsed==0)) return(false);

    bool Result_Ok=true;

    for(uint8_t i=0; i<CurrentThreadsUsed; i++)
    {
        MT_Thread[i].f_process=1;
        Result_Ok=(ResetEvent(jobFinished[i])!=FALSE) && Result_Ok;
        Result_Ok=(SetEvent(nextJob[i])!=FALSE) && Result_Ok;
    }

    return(Result_Ok);
}
#endif


#ifdef THREADPOOL_WINDOWS10
bool ThreadPool::WaitThreadsEnd(void)
{
    if ((!Status_Ok) || (CurrentThreadsUsed==0)) return(false);

    LONG remaining;
    bool Result_Ok=true;

    while ((remaining=InterlockedCompareExchange(&JobsRemaining,0,0))!=0)
    {
        if (WaitOnAddress(&JobsRemaining,&remaining,sizeof(LONG),INFINITE)==FALSE)
        {
            Result_Ok=false;
            Sleep(1);
        }
    }

    return((InterlockedCompareExchange(&WorkerError,0,0)==0) && Result_Ok);
}
#else
bool ThreadPool::WaitThreadsEnd(void)
{
    if ((!Status_Ok) || (CurrentThreadsUsed==0)) return(false);

    bool Result_Ok=true;
    uint8_t ThreadRemains=CurrentThreadsUsed;
    HANDLE *ijobFinished=jobFinished;

    while (ThreadRemains>0)
    {
        const uint8_t n=min(ThreadRemains,MAXIMUM_WAIT_OBJECTS);

        Result_Ok=(WaitForMultipleObjects(n,ijobFinished,TRUE,INFINITE)!=WAIT_FAILED) && Result_Ok;
        ijobFinished+=n;
        ThreadRemains-=n;
    }

    for(uint8_t i=0; i<CurrentThreadsUsed; i++)
        MT_Thread[i].f_process=0;

    return(Result_Ok);
}
#endif
