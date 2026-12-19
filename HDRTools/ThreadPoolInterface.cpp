/*
 *  Threadpool
 *
 *  Create and manage a threadpool.
 *  Copyright (C) 2017-2026 JPSDR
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


#include "./ThreadPoolInterface.h"
#include "./ThreadPool.h"

#ifdef THREADPOOL_WINDOWS10
    #pragma comment(lib,"Synchronization.lib")
#endif

#define myfree(ptr) if (ptr!=nullptr) { free(ptr); ptr=nullptr;}
#define myCloseHandle(ptr) if (ptr!=nullptr) { CloseHandle(ptr); ptr=nullptr;}
#define mydelete(ptr) if (ptr!=nullptr) { delete ptr; ptr=nullptr;}

#ifdef THREADPOOL_WINDOWS10
    #define myCloseJobsEnded(ptr) if (ptr!=nullptr) { free((void *)ptr); ptr=nullptr;}
#else
    #define myCloseJobsEnded(ptr) myCloseHandle(ptr)
#endif

static ThreadPool *ptrPool[MAX_THREAD_POOL];

UserData::UserData(void)
{
	UserId=0;
	AllowSeveral=false;
	AllowWaiting=true;
	AllowTimeOut=false;
	AllowRetryMax=false;
	TimeOut=100;
	RetryMax=2;
	NbrePool=0;
	for (uint8_t i=0; i<MAX_THREAD_POOL; i++)
		UsedPool[i]=-1;
}

UserData::~UserData(void) {};

ThreadPoolInterface* ThreadPoolInterface::Init(uint8_t num)
{

	static ThreadPoolInterface PoolInterface;

	if ((num>0) && PoolInterface.Status_Ok && !PoolInterface.Error_Occured)
	{
		if (PoolInterface.GetMutex())
		{
			if (PoolInterface.Status_Ok && !PoolInterface.Error_Occured)
			{
				if (PoolInterface.EnterCS())
				{
					if (PoolInterface.Status_Ok && !PoolInterface.Error_Occured)
					{
						if (num>=MAX_THREAD_POOL) num=MAX_THREAD_POOL;
					
						if (num>PoolInterface.NbrePool)
						{
							if (PoolInterface.CreatePoolEvent(num))
							{
								bool ok=true;

								while ((PoolInterface.NbrePool<num) && ok)
								{
									ptrPool[PoolInterface.NbrePool]= new ThreadPool();
									ok=ok && (ptrPool[PoolInterface.NbrePool]!=nullptr);
									PoolInterface.NbrePool++;
								}
								if (!ok)
								{
									PoolInterface.Error_Occured=true;
									PoolInterface.FreePool();
									PoolInterface.Status_Ok=false;
									PoolInterface.FreeData();
								}
							}
							else
							{
								PoolInterface.FreePool();
								PoolInterface.Status_Ok=false;
								PoolInterface.FreeData();
							}
						}
					}
					PoolInterface.LeaveCS();
				}
			}
			PoolInterface.FreeMutex();
		}
	}

	return(&PoolInterface);
}


bool ThreadPoolInterface::EnterCS(void)
{
	if ((!Status_Ok) || Error_Occured) return(false);
	else
	{
		EnterCriticalSection(&CriticalSection);
		return(true);
	}
}


void ThreadPoolInterface::LeaveCS(void)
{
	LeaveCriticalSection(&CriticalSection);
}


bool ThreadPoolInterface::GetMutex(void)
{
	if ((!Status_Ok) || Error_Occured) return(false);
	else
	{
		WaitForSingleObject(ghMutexResources,INFINITE);
		return(true);
	}
}


void ThreadPoolInterface::FreeMutex(void)
{
	ReleaseMutex(ghMutexResources);
}


bool ThreadPoolInterface::CreatePoolEvent(uint8_t num)
{
	if ((!Status_Ok) || (num==0) || Error_Occured)  return(false);

	bool ok=true;

	if (num>NbrePoolEvent)
	{
		while((NbrePoolEvent<num) && ok)
		{
#ifdef THREADPOOL_WINDOWS10
			JobsEnded[NbrePoolEvent]=(volatile LONG *)malloc(sizeof(LONG));
			if (JobsEnded[NbrePoolEvent]!=nullptr) *JobsEnded[NbrePoolEvent]=1;
#else
			JobsEnded[NbrePoolEvent]=CreateEvent(NULL,TRUE,TRUE,NULL);
#endif
			ThreadPoolFree[NbrePoolEvent]=CreateEvent(NULL,TRUE,TRUE,NULL);
			ok=ok && (JobsEnded[NbrePoolEvent]!=nullptr) && (ThreadPoolFree[NbrePoolEvent]!=nullptr);
			NbrePoolEvent++;
		}
		if (!ok) Error_Occured=true;
	}
	return(ok);
}


void ThreadPoolInterface::FreeData(void)
{
	int16_t i;

	if (NbrePool>0)
	{
		for(i=NbrePool-1; i>=0; i--)
			mydelete(ptrPool[i]);
		NbrePool=0;
	}

	if (NbrePoolEvent>0)
	{
		for(i=NbrePoolEvent-1; i>=0; i--)
		{
			myCloseHandle(ThreadPoolFree[i]);
			myCloseJobsEnded(JobsEnded[i]);
		}
		NbrePoolEvent=0;
	}

	myCloseHandle(EndExclusive);
}


void ThreadPoolInterface::FreePool(int8_t nPool)
{
	if (nPool==-1) FreePool();
	else
	{
		if ((nPool>=0) && (nPool<(int8_t)NbrePool))
		{
			if (ptrPool[nPool]!=nullptr)
			{
				ThreadPoolWaitFree[nPool]=true;
				while(ThreadPoolRequested[nPool])
				{
					LeaveCriticalSection(&CriticalSection);
					WaitForSingleObject(ThreadPoolFree[nPool],INFINITE);
					EnterCriticalSection(&CriticalSection);
				}
				ptrPool[nPool]->DeAllocateThreads();
				ThreadPoolWaitFree[nPool]=false;
				ThreadPoolUserId[nPool]=0;
			}

			const std::vector<UserData>::size_type NbreUsers=TabId.size();

			if (NbreUsers>0)
			{
				for(std::vector<UserData>::size_type i=0; i<NbreUsers; i++)
				{
					int8_t j=0;

					while ((j<MAX_THREAD_POOL) && (TabId[i].UsedPool[j]!=nPool)) j++;
					if (j<MAX_THREAD_POOL)
					{
						TabId[i].UsedPool[j]=-1;
						TabId[i].NbrePool--;
					}
				}
			}
		}
	}
}


void ThreadPoolInterface::FreePool(void)
{
	if (NbrePool>0)
	{
		for(uint16_t i=0; i<NbrePool; i++)
			ThreadPoolWaitFree[i]=true;
		for(int16_t i=NbrePool-1; i>=0; i--)
		{
			if (ptrPool[i]!=nullptr)
			{
				while(ThreadPoolRequested[i])
				{
					LeaveCriticalSection(&CriticalSection);
					WaitForSingleObject(ThreadPoolFree[i],INFINITE);
					EnterCriticalSection(&CriticalSection);
				}
				ptrPool[i]->DeAllocateThreads();
			}
		}
		for(uint16_t i=0; i<NbrePool; i++)
		{
			ThreadPoolWaitFree[i]=false;
			ThreadPoolUserId[i]=0;
		}
	}

	const std::vector<UserData>::size_type NbreUsers=TabId.size();

	if (NbreUsers>0)
	{
		for(std::vector<UserData>::size_type i=0; i<NbreUsers; i++)
		{
			TabId[i].NbrePool=0;
			for(uint8_t j=0; j<MAX_THREAD_POOL; j++)
				TabId[i].UsedPool[j]=-1;
		}
	}
}


ThreadPoolInterface::ThreadPoolInterface(void):CSectionOk(FALSE),Status_Ok(false),Error_Occured(false),
	NbrePool(0),NbrePoolEvent(0),ghMutexResources(nullptr)
{
	EndExclusive=nullptr;

	CSectionOk=InitializeCriticalSectionAndSpinCount(&CriticalSection,4000);
	if (CSectionOk==TRUE)
	{
		ghMutexResources=CreateMutex(NULL,FALSE,NULL);
		EndExclusive=CreateEvent(NULL,TRUE,TRUE,NULL);

		if ((ghMutexResources==nullptr) || (EndExclusive==nullptr))
		{
			myCloseHandle(ghMutexResources);
			myCloseHandle(EndExclusive);

			CSectionOk=FALSE;
			DeleteCriticalSection(&CriticalSection);
		}
		else Status_Ok=true;
	}

	ExclusiveMode=false;

	TabId.clear();

	for (uint8_t i=0; i<MAX_THREAD_POOL; i++)
	{
		JobsEnded[i]=nullptr;
		ThreadPoolFree[i]=nullptr;
		ThreadPoolRequested[i]=false;
		ThreadPoolReleased[i]=false;
		ThreadWaitEnd[i]=false;
		ThreadPoolWaitFree[i]=false;
		ThreadPoolUserId[i]=0;
		JobsRunning[i]=false;
		ptrPool[i]=nullptr;
	}
}


ThreadPoolInterface::~ThreadPoolInterface(void)
{
	FreeData();
	myCloseHandle(ghMutexResources);
	if (CSectionOk==TRUE) DeleteCriticalSection(&CriticalSection);
	TabId.clear();
}


uint8_t ThreadPoolInterface::GetThreadNumber(uint8_t thread_number,bool logical)
{
    if (!CSectionOk) return(0);

    EnterCriticalSection(&CriticalSection);

    const uint8_t out = (Status_Ok && (NbrePool>0)) ? ptrPool[0]->GetThreadNumber(thread_number,logical):0;

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


bool ThreadPoolInterface::CreatePool(uint8_t num)
{
	if ((!Status_Ok) || Error_Occured || (num==0) || (num>MAX_THREAD_POOL)) return(false);
	
	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured) 
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}
	
	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	if (num<=NbrePool)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(true);
	}
	
	if (CreatePoolEvent(num))
	{
		bool ok=true;

		while ((NbrePool<num) && ok)
		{
			ptrPool[NbrePool]= new ThreadPool();
			ok=ok && (ptrPool[NbrePool]!=nullptr);
			NbrePool++;
		}
		if (!ok)
		{
			Error_Occured=true;
			FreePool();
			Status_Ok=false;
			FreeData();
		}
	}
	else
	{
		Error_Occured=true;
		FreePool();
		Status_Ok=false;
		FreeData();
	}
	
	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);
	
	return(Status_Ok);
}


int16_t ThreadPoolInterface::AddPool(uint8_t num)
{
	if ((!Status_Ok) || Error_Occured || (num==0)) return(-1);
	
	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured || ((NbrePool+num)>MAX_THREAD_POOL)) 
	{
		ReleaseMutex(ghMutexResources);
		return(-1);
	}
	
	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(-1);
	}
	
	int16_t CurrentPool=(int16_t)NbrePool;
	uint8_t numP=NbrePool+num;
	
	if (CreatePoolEvent(numP))
	{
		bool ok=true;

		while ((NbrePool<numP) && ok)
		{
			ptrPool[NbrePool]= new ThreadPool();
			ok=ok && (ptrPool[NbrePool]!=nullptr);
			NbrePool++;
		}
		if (!ok)
		{
			Error_Occured=true;
			FreePool();
			Status_Ok=false;
			FreeData();
			CurrentPool=-1;
		}
	}
	else
	{
		Error_Occured=true;
		FreePool();
		Status_Ok=false;
		FreeData();
		CurrentPool=-1;
	}
	
	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);
	
	return(CurrentPool);
}


bool ThreadPoolInterface::DeletePool(uint8_t num)
{
	if ((!Status_Ok) || Error_Occured || (num==0)) return(false);
	
	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured || (num>NbrePool))
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}
	
	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}
	
	uint8_t CurrentPool=NbrePool;	
	int16_t CurrentNum=(int16_t)CurrentPool-1;
	
	for(uint8_t i=0; i<num; i++)
	{
		if (ptrPool[CurrentNum]!=nullptr)
		{
			ThreadPoolWaitFree[CurrentNum]=true;
			while(ThreadPoolRequested[CurrentNum])
			{
				LeaveCriticalSection(&CriticalSection);
				WaitForSingleObject(ThreadPoolFree[CurrentNum],INFINITE);
				EnterCriticalSection(&CriticalSection);
			}
			ptrPool[CurrentNum]->DeAllocateThreads();

			const std::vector<UserData>::size_type NbreUsers=TabId.size();

			if (NbreUsers>0)
			{
				for (std::vector<UserData>::size_type j=0; j<NbreUsers; j++)
				{
					int8_t k=0;

					while ((k<MAX_THREAD_POOL) && (TabId[j].UsedPool[k]!=(int8_t)CurrentNum)) k++;
					if (k<MAX_THREAD_POOL)
					{
						TabId[j].UsedPool[k]=-1;
						TabId[j].NbrePool--;
					}
				}
			}

			ThreadPoolRequested[CurrentNum]=false;
			JobsRunning[CurrentNum]=false;
			ThreadPoolReleased[CurrentNum]=false;
			ThreadWaitEnd[CurrentNum]=false;
			ThreadPoolUserId[CurrentNum]=0;
			ThreadPoolWaitFree[CurrentNum]=false;

			CurrentNum--;
			NbrePool--;
		}
	}
	
	CurrentNum=(int16_t)CurrentPool-1;
	for(uint8_t i=0; i<num; i++)
	{
		mydelete(ptrPool[CurrentNum]);
		CurrentNum--;
	}
	
	CurrentNum=(int16_t)CurrentPool-1;
	for(uint8_t i=0; i<num; i++)
	{
		myCloseHandle(ThreadPoolFree[CurrentNum]);
		myCloseJobsEnded(JobsEnded[CurrentNum]);
		CurrentNum--;
	}
	
	NbrePoolEvent-=num;
	
	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);
	
	return(true);
}


bool ThreadPoolInterface::RemovePool(uint8_t num)
{
	if ((!Status_Ok) || Error_Occured) return(false);
	
	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured || (num>=NbrePool))
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}
	
	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}
	
	if (ptrPool[num]!=nullptr)
	{
		ThreadPoolWaitFree[num]=true;
		while(ThreadPoolRequested[num])
		{
			LeaveCriticalSection(&CriticalSection);
			WaitForSingleObject(ThreadPoolFree[num],INFINITE);
			EnterCriticalSection(&CriticalSection);
		}
		ptrPool[num]->DeAllocateThreads();
		ThreadPoolUserId[num]=0;
		ThreadPoolWaitFree[num]=false;
	}

	mydelete(ptrPool[num]);
	myCloseHandle(ThreadPoolFree[num]);
	myCloseJobsEnded(JobsEnded[num]);
	
	if (num<(NbrePool-1))
	{
		for(uint8_t i=num; i<NbrePool-1; i++)
		{
			ptrPool[i]=ptrPool[i+1];
			ThreadPoolFree[i]=ThreadPoolFree[i+1];
			JobsEnded[i]=JobsEnded[i+1];
			ThreadPoolRequested[i]=ThreadPoolRequested[i+1];
			JobsRunning[i]=JobsRunning[i+1];
			ThreadPoolReleased[i]=ThreadPoolReleased[i+1];
			ThreadWaitEnd[i]=ThreadWaitEnd[i+1];
			ThreadPoolUserId[i]=ThreadPoolUserId[i+1];
			ThreadPoolWaitFree[i]=ThreadPoolWaitFree[i+1];
		}
	}
	
	const std::vector<UserData>::size_type NbreUsers=TabId.size();

	if (NbreUsers>0)
	{
		for (std::vector<UserData>::size_type i=0; i<NbreUsers; i++)
		{
			for(int8_t j=0; j<MAX_THREAD_POOL; j++)
			{
				if (TabId[i].UsedPool[j]==(int8_t)num)
				{
					TabId[i].UsedPool[j]=-1;
					TabId[i].NbrePool--;
				}
				else
				{
					if (TabId[i].UsedPool[j]>(int8_t)num) TabId[i].UsedPool[j]--;
				}
			}
		}
	}
	
	NbrePool--;
	NbrePoolEvent--;

	ptrPool[NbrePool]=nullptr;
	ThreadPoolFree[NbrePool]=nullptr;
	JobsEnded[NbrePool]=nullptr;

	ThreadPoolRequested[NbrePool]=false;
	JobsRunning[NbrePool]=false;
	ThreadPoolReleased[NbrePool]=false;
	ThreadWaitEnd[NbrePool]=false;
	ThreadPoolUserId[NbrePool]=0;
	ThreadPoolWaitFree[NbrePool]=false;

	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);
	
	return(true);
}


bool ThreadPoolInterface::AllocateThreads(uint8_t thread_number,uint16_t offset_core,uint8_t offset_ht,
	bool UseMaxPhysCore,bool SetAffinity,bool sleep,ThreadLevelName priority,int8_t nPool)
{
	if ((!Status_Ok) || Error_Occured || (thread_number==0) || (nPool<-1)) return(false);

	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured  || (NbrePool==0) || (nPool>=(int8_t)NbrePool))
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	if (nPool==-1)
	{
		for(uint8_t i=0; i<NbrePool; i++)
		{
			if (thread_number>ptrPool[i]->GetCurrentThreadAllocated())
			{
				while (JobsRunning[i])
				{
					LeaveCriticalSection(&CriticalSection);
#ifdef THREADPOOL_WINDOWS10
					const LONG running=0;
					if (WaitOnAddress(JobsEnded[i],(PVOID)&running,sizeof(LONG),INFINITE)==FALSE)
						Sleep(1);
#else
					WaitForSingleObject(JobsEnded[i],INFINITE);
#endif
					EnterCriticalSection(&CriticalSection);
					if ((!Status_Ok) || Error_Occured)
					{
						LeaveCriticalSection(&CriticalSection);
						ReleaseMutex(ghMutexResources);
						return(false);
					}
				}
				bool ok=ptrPool[i]->AllocateThreads(thread_number,offset_core,offset_ht,UseMaxPhysCore,
					SetAffinity,sleep,priority);
				if (!ok)
				{
					Error_Occured=true;
					FreePool();
					Status_Ok=false;
					FreeData();
					LeaveCriticalSection(&CriticalSection);
					ReleaseMutex(ghMutexResources);
					return(false);
				}
			}
		}
	}
	else
	{
		if (thread_number>ptrPool[nPool]->GetCurrentThreadAllocated())
		{
			while (JobsRunning[nPool])
			{
				LeaveCriticalSection(&CriticalSection);
#ifdef THREADPOOL_WINDOWS10
				const LONG running=0;
				if (WaitOnAddress(JobsEnded[nPool],(PVOID)&running,sizeof(LONG),INFINITE)==FALSE)
					Sleep(1);
#else
				WaitForSingleObject(JobsEnded[nPool],INFINITE);
#endif
				EnterCriticalSection(&CriticalSection);
				if ((!Status_Ok) || Error_Occured)
				{
					LeaveCriticalSection(&CriticalSection);
					ReleaseMutex(ghMutexResources);
					return(false);
				}
			}
			bool ok=ptrPool[nPool]->AllocateThreads(thread_number,offset_core,offset_ht,UseMaxPhysCore,
				SetAffinity,sleep,priority);
			if (!ok)
			{
				Error_Occured=true;
				FreePool();
				Status_Ok=false;
				FreeData();
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				return(false);
			}
		}
	}

	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);

	return(true);
}


inline int32_t ThreadPoolInterface::GetUserIdIndex(uint32_t UserId)
{
	const std::vector<UserData>::size_type NbreUsers=TabId.size();

	if ((UserId==0) || (NbreUsers==0)) return(-1);

	std::vector<UserData>::size_type i=0;

	while ((NbreUsers>i) && (TabId[i].UserId!=UserId)) i++;

	if (i==NbreUsers) return(-1);
	else return((int32_t)i);
}


bool ThreadPoolInterface::GetUserId(uint32_t &UserId)
{
	if ((!Status_Ok) || Error_Occured) return(false);

	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured)
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	const std::vector<UserData>::size_type NbreUsers=TabId.size();

	bool ret_status=true;

	if (UserId==0)
	{
		uint32_t user=1;

		if (NbreUsers>0)
		{
			bool found=false;

			while (!found && (user<=NbreUsers))
			{
				std::vector<UserData>::size_type i=0;
				bool search=true;

				while (search && (i<NbreUsers))
					search=search && (TabId[i++].UserId!=user);
				found=search;
				if (!found) user++;
			}
		}

		UserData userD;

		userD.UserId=user;
		TabId.push_back(userD);

		ret_status=TabId.size()>NbreUsers;
		if (ret_status) UserId=user;
	}
	else ret_status=(GetUserIdIndex(UserId)!=-1);

	LeaveCriticalSection(&CriticalSection);

	return(ret_status);
}


bool ThreadPoolInterface::ChangeThreadsAffinity(uint16_t offset_core,uint8_t offset_ht,bool UseMaxPhysCore,bool SetAffinity,int8_t nPool)
{
	if ((!Status_Ok) || Error_Occured || (nPool<-1)) return(false);

	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured || (nPool>=(int8_t)NbrePool))
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured )
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	if (nPool==-1)
	{
		for(uint8_t i=0; i<NbrePool; i++)
		{
			if (ptrPool[i]->GetCurrentThreadAllocated()>0)
			{
				bool ok=ptrPool[i]->ChangeThreadsAffinity(offset_core,offset_ht,UseMaxPhysCore,SetAffinity);
				if (!ok)
				{
					Error_Occured=true;
					FreePool();
					Status_Ok=false;
					FreeData();
					LeaveCriticalSection(&CriticalSection);
					ReleaseMutex(ghMutexResources);
					return(false);
				}
			}
		}
	}
	else
	{
		if (ptrPool[nPool]->GetCurrentThreadAllocated()>0)
		{
			bool ok=ptrPool[nPool]->ChangeThreadsAffinity(offset_core,offset_ht,UseMaxPhysCore,SetAffinity);
			if (!ok)
			{
				Error_Occured=true;
				FreePool();
				Status_Ok=false;
				FreeData();
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				return(false);
			}
		}
	}

	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);

	return(true);
}


bool ThreadPoolInterface::ChangeThreadsLevel(ThreadLevelName priority,int8_t nPool)
{
	if ((!Status_Ok) || Error_Occured || (nPool<-1)) return(false);

	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured || (nPool>=(int8_t)NbrePool))
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	EnterCriticalSection(&CriticalSection);
	if ((!Status_Ok) || Error_Occured )
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	if (nPool==-1)
	{
		for(uint8_t i=0; i<NbrePool; i++)
		{
			if (ptrPool[i]->GetCurrentThreadAllocated()>0)
			{
				bool ok=ptrPool[i]->ChangeThreadsLevel(priority);
				if (!ok)
				{
					Error_Occured=true;
					FreePool();
					Status_Ok=false;
					FreeData();
					LeaveCriticalSection(&CriticalSection);
					ReleaseMutex(ghMutexResources);
					return(false);
				}
			}
		}
	}
	else
	{
		if (ptrPool[nPool]->GetCurrentThreadAllocated()>0)
		{
			bool ok=ptrPool[nPool]->ChangeThreadsLevel(priority);
			if (!ok)
			{
				Error_Occured=true;
				FreePool();
				Status_Ok=false;
				FreeData();
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				return(false);
			}
		}
	}

	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);

	return(true);
}


bool ThreadPoolInterface::DeAllocatePoolThreads(uint8_t nPool,bool check)
{
	if ((!Status_Ok) || (nPool<0)) return(false);

	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || (nPool>=NbrePool))
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	EnterCriticalSection(&CriticalSection);

	if (!Status_Ok)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	bool ok=true;

	const std::vector<UserData>::size_type NbreUsers=TabId.size();

	if (check && (NbreUsers>0))
	{
		for (std::vector<UserData>::size_type i=0; i<NbreUsers; i++)
			for(int8_t j=0; j<MAX_THREAD_POOL; j++)
				ok=ok && (TabId[i].UsedPool[j]!=nPool);
	}
	if (ok) FreePool(nPool);

	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);

	return(true);
}


bool ThreadPoolInterface::RemoveUserId(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || (index==-1))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	for(int8_t j=0; j<MAX_THREAD_POOL; j++)
	{
		int8_t nPool=TabId[index].UsedPool[j];

		if ((nPool>=0) && (nPool<(int8_t)NbrePool) && (ThreadPoolUserId[nPool]==UserId))
		{
			while (ThreadPoolRequested[nPool])
			{
				HANDLE h;
				HANDLE hProcess=GetCurrentProcess();

				if (DuplicateHandle(hProcess,ThreadPoolFree[nPool],
					hProcess,&h,0,FALSE,DUPLICATE_SAME_ACCESS)==FALSE)
				{
					LeaveCriticalSection(&CriticalSection);
					return(false);
				}

				LeaveCriticalSection(&CriticalSection);
				const DWORD resultWait=WaitForSingleObject(h,100);
				CloseHandle(h);
				EnterCriticalSection(&CriticalSection);

				if (resultWait==WAIT_FAILED)
				{
					LeaveCriticalSection(&CriticalSection);
					return(false);
				}

				index=GetUserIdIndex(UserId);
				if ((!Status_Ok) || (index==-1))
				{
					LeaveCriticalSection(&CriticalSection);
					return(false);
				}

				nPool=TabId[index].UsedPool[j];

				if ((nPool<0) || (nPool>=(int8_t)NbrePool) || (ThreadPoolUserId[nPool]!=UserId))
					break;
			}
		}
	}

	std::vector<UserData>::iterator it=TabId.begin()+(std::vector<UserData>::size_type)index;

	TabId.erase(it);

	LeaveCriticalSection(&CriticalSection);

	return(true);
}


bool ThreadPoolInterface::DeAllocateUserThreads(uint32_t UserId,bool check)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	WaitForSingleObject(ghMutexResources,INFINITE);

	if (!Status_Ok)
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || (index==-1))
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	int8_t UsedPool[MAX_THREAD_POOL];

	memcpy(UsedPool,(void *)TabId[index].UsedPool,sizeof(UsedPool));

	const std::vector<UserData>::size_type NbreUsers=TabId.size();

	bool ok=true;

	if (check && (NbreUsers>0))
	{
		for(int8_t i=0; i<MAX_THREAD_POOL; i++)
		{
			int8_t nPool=UsedPool[i];

			if ((nPool>=0) && (nPool<(int8_t)NbrePool) && (ThreadPoolUserId[nPool]==UserId))
			{
				for (std::vector<UserData>::size_type j=0; j<NbreUsers; j++)
				{
					if (TabId[j].UserId!=UserId)
					{
						for(int8_t k=0; k<MAX_THREAD_POOL; k++)
							ok=ok && (TabId[j].UsedPool[k]!=nPool);
					}
				}
			}
		}
	}

	if (ok)
	{
		for(int8_t i=0; i<MAX_THREAD_POOL; i++)
		{
			int8_t nPool=UsedPool[i];

			if ((nPool>=0) && (nPool<(int8_t)NbrePool) && (ThreadPoolUserId[nPool]==UserId)) FreePool(nPool);
		}
	}

	index=GetUserIdIndex(UserId);

	if (index!=-1)
	{
		std::vector<UserData>::iterator it=TabId.begin()+
			(std::vector<UserData>::size_type)index;

		TabId.erase(it);
	}

	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);

	return(true);
}


bool ThreadPoolInterface::DeAllocateAllThreads(bool check)
{
	if (!Status_Ok) return(false);

	WaitForSingleObject(ghMutexResources,INFINITE);

	if (!Status_Ok)
	{
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	EnterCriticalSection(&CriticalSection);

	if (!Status_Ok)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		return(false);
	}

	if (!(check && (TabId.size()>0))) FreePool();

	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);

	return(true);
}


bool ThreadPoolInterface::RequestThreadPool(uint32_t UserId,uint8_t thread_number,Public_MT_Data_Thread *Data,
	ThreadLevelName priority,int8_t nPool,bool Exclusive)
{
	int8_t idx;

	if (!RequestThreadPool(UserId,idx,thread_number,Data,priority,nPool,Exclusive) || (nPool==-1) || (idx==-1)) return(false);
	else return(true);
}


bool ThreadPoolInterface::RequestThreadPool(uint32_t UserId,int8_t &idxPool,uint8_t thread_number,Public_MT_Data_Thread *Data)
{
	int8_t nPool=-1;

	if (!RequestThreadPool(UserId,idxPool,thread_number,Data,NoneThreadLevel,nPool,false) || (nPool==-1)) return(false);
	else return(true);
}


bool ThreadPoolInterface::RequestThreadPool(uint32_t UserId,int8_t &idxPool,uint8_t thread_number,Public_MT_Data_Thread *Data,
	ThreadLevelName priority)
{
	int8_t nPool=-1;

	if (!RequestThreadPool(UserId,idxPool,thread_number,Data,priority,nPool,false) || (nPool==-1)) return(false);
	else return(true);
}


bool ThreadPoolInterface::RequestThreadPool(uint32_t UserId,int8_t &idxPool,uint8_t thread_number,Public_MT_Data_Thread *Data,
	ThreadLevelName priority,int8_t &nPool,bool Exclusive)
{
	bool AllowSeveral,AllowWaiting;

	idxPool=-1;

	if ((!Status_Ok) || Error_Occured || (UserId==0) || (nPool<-1) || (thread_number==0) || (Data==nullptr))
	{
		nPool=-1;
		return(false);
	}

	WaitForSingleObject(ghMutexResources,INFINITE);

	if ((!Status_Ok) || Error_Occured  || (nPool>=(int8_t)NbrePool))
	{
		ReleaseMutex(ghMutexResources);
		nPool=-1;
		return(false);
	}

	EnterCriticalSection(&CriticalSection);

	int32_t userindex=GetUserIdIndex(UserId);

	if ((!Status_Ok) || Error_Occured || (userindex==-1))
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		nPool=-1;
		return(false);
	}

	AllowSeveral=TabId[userindex].AllowSeveral;
	AllowWaiting=TabId[userindex].AllowWaiting;

	if (TabId[userindex].NbrePool>0)
	{
		for (int8_t i=0; i<MAX_THREAD_POOL; i++)
		{
			int8_t nP=TabId[userindex].UsedPool[i];

			if ((nP<-1) || (nP>=(int8_t)NbrePool))
			{
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				nPool=-1;
				return(false);
			}

			if (nP>=0) 
			{
				if ((!ThreadPoolRequested[nP]) || (ThreadPoolUserId[nP]!=UserId)) 
				{
					LeaveCriticalSection(&CriticalSection);
					ReleaseMutex(ghMutexResources);
					nPool=-1;
					return(false);
				}

				if ((!AllowSeveral) && (thread_number==ptrPool[nP]->GetCurrentThreadUsed()))
				{
					LeaveCriticalSection(&CriticalSection);
					ReleaseMutex(ghMutexResources);
					nPool=nP;
					idxPool=i;
					return(true);
				}
			}
		}

		if ((nPool>=0) && (thread_number>ptrPool[nPool]->GetCurrentThreadAllocated()))
		{
			LeaveCriticalSection(&CriticalSection);
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}
	}

	bool dealocate_curent=false;

	if (nPool==-1)
	{
		bool check_ok=false;

		for(uint8_t i=0; i<NbrePool; i++)
			check_ok=check_ok || (thread_number<=ptrPool[i]->GetCurrentThreadAllocated());
		if (!check_ok)
		{
			LeaveCriticalSection(&CriticalSection);
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}

		if ((!AllowSeveral) && (TabId[userindex].NbrePool>0)) dealocate_curent=true;
	}
	else
	{
		if (TabId[userindex].NbrePool==0)
		{
			if (thread_number>ptrPool[nPool]->GetCurrentThreadAllocated())
			{
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				nPool=-1;
				return(false);
			}
		}
		else dealocate_curent=!AllowSeveral;
	}
	
	if (dealocate_curent)
	{
		LeaveCriticalSection(&CriticalSection);
		if (!ReleaseThreadPool(UserId,true))
		{
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}
		EnterCriticalSection(&CriticalSection);
		userindex=GetUserIdIndex(UserId);
		if ((!Status_Ok) || Error_Occured || (userindex==-1))
		{
			LeaveCriticalSection(&CriticalSection);
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}
	}

	if (!AllowWaiting)
	{
		uint8_t NbUsed=0;

		for (uint8_t i=0; i<NbrePool; i++)
			if (ThreadPoolRequested[i]) NbUsed++;

		if (NbUsed==NbrePool)
		{
			LeaveCriticalSection(&CriticalSection);
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}
	}

	const DWORD TimeOutWait=(TabId[userindex].AllowTimeOut)?TabId[userindex].TimeOut:INFINITE;
	const bool EnableCount=TabId[userindex].AllowRetryMax;
	const uint8_t NbreMaxRetry=TabId[userindex].RetryMax;
	DWORD resultWait;
	uint8_t CptRetry=0;

	while (ExclusiveMode && (CptRetry<NbreMaxRetry))
	{
		LeaveCriticalSection(&CriticalSection);
		resultWait=WaitForSingleObject(EndExclusive,TimeOutWait);
		EnterCriticalSection(&CriticalSection);
		userindex=GetUserIdIndex(UserId);
		if ((!Status_Ok) || Error_Occured || (userindex==-1)
			|| (resultWait==WAIT_TIMEOUT) || (resultWait==WAIT_FAILED))
		{
			LeaveCriticalSection(&CriticalSection);
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}
		if (EnableCount) CptRetry++;
	}
	if (ExclusiveMode)
	{
		LeaveCriticalSection(&CriticalSection);
		ReleaseMutex(ghMutexResources);
		nPool=-1;
		return(false);
	}

	CptRetry=0;
	if (nPool==-1)
	{
		if ((NbrePool>1) && (!Exclusive))
		{
			HANDLE TabTemp[MAX_THREAD_POOL];
			uint8_t TabNbre[MAX_THREAD_POOL];

			uint8_t Nbre=0;
			for(uint8_t i=0; i<NbrePool; i++)
			{
				if (thread_number<=ptrPool[i]->GetCurrentThreadAllocated())
				{
					TabTemp[Nbre]=ThreadPoolFree[i];
					TabNbre[Nbre++]=i;
					if (!ThreadPoolRequested[i]) nPool=i;
				}
			}

			bool PoolFree=(nPool==-1)?false:true;
		
			while ((!PoolFree) && (CptRetry<NbreMaxRetry))
			{	
				LeaveCriticalSection(&CriticalSection);
				resultWait=WaitForMultipleObjects(Nbre,TabTemp,FALSE,TimeOutWait);
				EnterCriticalSection(&CriticalSection);
				userindex=GetUserIdIndex(UserId);
				if ((!Status_Ok) || Error_Occured || (userindex==-1)
					|| (resultWait==WAIT_TIMEOUT) || (resultWait==WAIT_FAILED))
				{
					LeaveCriticalSection(&CriticalSection);
					ReleaseMutex(ghMutexResources);
					nPool=-1;
					return(false);
				}
				nPool=(int8_t)TabNbre[(resultWait-WAIT_OBJECT_0)];
				PoolFree=!ThreadPoolRequested[nPool];
				if (EnableCount) CptRetry++;
			}
			if (!PoolFree)
			{
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				nPool=-1;
				return(false);
			}
		}
		else
		{
			int8_t i=0;
			while ((i<NbrePool) && (thread_number>ptrPool[i]->GetCurrentThreadAllocated())) i++;
			nPool=i;
		}
	}

	CptRetry=0;
	if ((!Exclusive) || (NbrePool==1))
	{
		while (ThreadPoolRequested[nPool] && (CptRetry<NbreMaxRetry))
		{
			LeaveCriticalSection(&CriticalSection);
			resultWait=WaitForSingleObject(ThreadPoolFree[nPool],TimeOutWait);
			EnterCriticalSection(&CriticalSection);
			userindex=GetUserIdIndex(UserId);
			if ((!Status_Ok) || Error_Occured || (userindex==-1)
				|| (resultWait==WAIT_TIMEOUT) || (resultWait==WAIT_FAILED))
			{
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				nPool=-1;
				return(false);
			}
			if (EnableCount) CptRetry++;
		}
		if (ThreadPoolRequested[nPool])
		{
			LeaveCriticalSection(&CriticalSection);
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}
	}
	else
	{
		bool PoolFree=true;
		
		for(uint8_t i=0; i<NbrePool; i++)
			PoolFree=PoolFree && (!ThreadPoolRequested[i]);		

		while ((!PoolFree) && (CptRetry<NbreMaxRetry))
		{
			LeaveCriticalSection(&CriticalSection);
			resultWait=WaitForMultipleObjects(NbrePool,ThreadPoolFree,TRUE,TimeOutWait);
			EnterCriticalSection(&CriticalSection);
			userindex=GetUserIdIndex(UserId);
			if ((!Status_Ok) || Error_Occured || (userindex==-1)
				|| (resultWait==WAIT_TIMEOUT) || (resultWait==WAIT_FAILED))
			{
				LeaveCriticalSection(&CriticalSection);
				ReleaseMutex(ghMutexResources);
				nPool=-1;
				return(false);
			}
			if (EnableCount) CptRetry++;
			PoolFree=true;
			for(uint8_t i=0; i<NbrePool; i++)
				PoolFree=PoolFree && (!ThreadPoolRequested[i]);
		}
		if (!PoolFree)
		{
			LeaveCriticalSection(&CriticalSection);
			ReleaseMutex(ghMutexResources);
			nPool=-1;
			return(false);
		}
	}
	
	bool out=ptrPool[nPool]->RequestThreadPool(thread_number,Data,priority);
	
	if (out)
	{
		ThreadPoolRequested[nPool]=true;
		ResetEvent(ThreadPoolFree[nPool]);
		if (Exclusive)
		{
			ExclusiveMode=true;
			ResetEvent(EndExclusive);
		}
		ThreadPoolUserId[nPool]=UserId;

		int8_t i=0;

		while ((i<MAX_THREAD_POOL) && (TabId[userindex].UsedPool[i]!=-1)) i++;
		if (i<MAX_THREAD_POOL)
		{
			idxPool=i;
			TabId[userindex].UsedPool[i]=nPool;
			TabId[userindex].NbrePool++;
		}
	}
	else nPool=-1;
	
	LeaveCriticalSection(&CriticalSection);
	ReleaseMutex(ghMutexResources);

	return(out);	
}


bool ThreadPoolInterface::ReleaseThreadPool(uint32_t UserId,bool sleep)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || (index==-1) || (TabId[index].NbrePool==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}


	bool ok=true;

	for (int8_t i=0; i<MAX_THREAD_POOL; i++)
	{
		int8_t nPool=TabId[index].UsedPool[i];

		if ((nPool>=0) && (nPool<(int8_t)NbrePool) && (ThreadPoolUserId[nPool]==UserId))
			ok=ReleaseThreadPoolCore(UserId,index,sleep,nPool,i) && ok;

		index=GetUserIdIndex(UserId);

		if ((!Status_Ok) || (index==-1))
		{
			ok=false;
			break;
		}

		if (TabId[index].NbrePool==0) break;
	}

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::ReleaseThreadPool(uint32_t UserId,bool sleep,int8_t idxPool)
{
	if ((!Status_Ok) || (UserId==0) || (idxPool<0) || (idxPool>=MAX_THREAD_POOL)) return(false);

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || (index==-1) || (TabId[index].NbrePool==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	int8_t nPool=TabId[index].UsedPool[idxPool];

	if ((nPool<-1) || (nPool>=(int8_t)NbrePool))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	if ((nPool==-1) || (ThreadPoolUserId[nPool]==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(true);
	}

	if (ThreadPoolUserId[nPool]!=UserId)
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=ReleaseThreadPoolCore(UserId,index,sleep,nPool,idxPool);

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::ReleaseThreadPoolCore(uint32_t UserId,int32_t index,bool sleep,int8_t nPool,int8_t idxPool)
{
	bool out=true;

	ThreadPoolReleased[nPool]=true;

	if (ThreadPoolRequested[nPool])
	{
		while (JobsRunning[nPool])
		{
#ifdef THREADPOOL_WINDOWS10
			volatile LONG *h=JobsEnded[nPool];
#else
			HANDLE h=JobsEnded[nPool];
#endif

			LeaveCriticalSection(&CriticalSection);
#ifdef THREADPOOL_WINDOWS10
			const LONG running=0;
			if (WaitOnAddress(h,(PVOID)&running,sizeof(LONG),INFINITE)==FALSE)
				Sleep(1);
#else
			WaitForSingleObject(h,INFINITE);
#endif
			EnterCriticalSection(&CriticalSection);

			index=GetUserIdIndex(UserId);
			if ((!Status_Ok) || (index==-1) || (TabId[index].NbrePool==0))
				return(false);

			nPool=TabId[index].UsedPool[idxPool];
			if ((nPool<0) || (nPool>=(int8_t)NbrePool) || (ThreadPoolUserId[nPool]!=UserId))
				return(false);
		}
		ThreadPoolRequested[nPool]=false;
		out=ptrPool[nPool]->ReleaseThreadPool(sleep);
		SetEvent(ThreadPoolFree[nPool]);
	}

	if (ExclusiveMode)
	{
		ExclusiveMode=false;
		SetEvent(EndExclusive);
	}

	ThreadPoolReleased[nPool]=false;
	ThreadPoolUserId[nPool]=0;
	TabId[index].NbrePool--;
	TabId[index].UsedPool[idxPool]=-1;

	return(out);
}


bool ThreadPoolInterface::StartThreads(uint32_t UserId)
{
	if ((!Status_Ok) || Error_Occured || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || Error_Occured || (index==-1) || (TabId[index].NbrePool==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;

	for (int8_t i=0; i<MAX_THREAD_POOL; i++)
	{
		int8_t nPool=TabId[index].UsedPool[i];

		if ((nPool>=0) && (nPool<(int8_t)NbrePool) && (ThreadPoolUserId[nPool]==UserId))
			ok=ok && StartThreadsCore(nPool);
	}

	LeaveCriticalSection(&CriticalSection);

#ifdef THREADPOOL_WINDOWS10
    if (!ok) WaitThreadsEnd(UserId);
#endif

	return(ok);
}


bool ThreadPoolInterface::StartThreads(uint32_t UserId,int8_t idxPool)
{
	if ((!Status_Ok) || Error_Occured || (UserId==0) || (idxPool<0) || (idxPool>=MAX_THREAD_POOL)) return(false);

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || Error_Occured || (index==-1) || (TabId[index].NbrePool==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	int8_t nPool=TabId[index].UsedPool[idxPool];

	if ((nPool<0) || (nPool>=(int8_t)NbrePool) || (ThreadPoolUserId[nPool]!=UserId))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=StartThreadsCore(nPool);

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


#ifdef THREADPOOL_WINDOWS10
bool ThreadPoolInterface::StartThreadsCore(int8_t nPool)
{
    if ((!ThreadPoolRequested[nPool]) || ThreadPoolReleased[nPool] || ThreadWaitEnd[nPool] || ThreadPoolWaitFree[nPool]) return(false);

    if (JobsRunning[nPool]) return(true);

    bool out=ptrPool[nPool]->StartThreads();

    if (out)
    {
        JobsRunning[nPool]=true;
        InterlockedExchange(JobsEnded[nPool],0);
    }
    else
    {
        ptrPool[nPool]->WaitThreadsEnd();
    }

    return(out);
}
#else
bool ThreadPoolInterface::StartThreadsCore(int8_t nPool)
{
    if ((!ThreadPoolRequested[nPool]) || ThreadPoolReleased[nPool] || ThreadWaitEnd[nPool] || ThreadPoolWaitFree[nPool]) return(false);

    if (JobsRunning[nPool]) return(true);

    bool out=ptrPool[nPool]->StartThreads();

    if (out)
    {
        JobsRunning[nPool]=true;
        ResetEvent(JobsEnded[nPool]);
    }

    return(out);
}
#endif


bool ThreadPoolInterface::WaitThreadsEnd(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || (index==-1) || (TabId[index].NbrePool==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;

	for (int8_t i=0; i<MAX_THREAD_POOL; i++)
	{
		int8_t nPool=TabId[index].UsedPool[i];

		if ((nPool>=0) && (nPool<(int8_t)NbrePool) && (ThreadPoolUserId[nPool]==UserId))
			ok=WaitThreadsEndCore(UserId,nPool,i) && ok;

		index=GetUserIdIndex(UserId);
		if ((!Status_Ok) || (index==-1) || (TabId[index].NbrePool==0))
		{
			ok=false;
			break;
		}
	}

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::WaitThreadsEnd(uint32_t UserId,int8_t idxPool)
{
	if ((!Status_Ok) || (UserId==0) || (idxPool<0) || (idxPool>=MAX_THREAD_POOL)) return(false);

	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || (index==-1))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	if (TabId[index].NbrePool==0)
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	int8_t nPool=TabId[index].UsedPool[idxPool];

	if ((nPool<0) || (nPool>=(int8_t)NbrePool) || (ThreadPoolUserId[nPool]!=UserId))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=WaitThreadsEndCore(UserId,nPool,idxPool);

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::WaitThreadsEndCore(uint32_t UserId,int8_t nPool,int8_t idxPool)
{
	if ((!ThreadPoolRequested[nPool]) || ThreadWaitEnd[nPool]) return(false);

	if (!JobsRunning[nPool]) return(true);
	
	ThreadWaitEnd[nPool]=true;

	ThreadPool *ptr=ptrPool[nPool];
	
	LeaveCriticalSection(&CriticalSection);
	bool out=ptr->WaitThreadsEnd();
	EnterCriticalSection(&CriticalSection);

	int32_t index=GetUserIdIndex(UserId);

	if ((!Status_Ok) || (index==-1) || (TabId[index].NbrePool==0)) return(false);

	nPool=TabId[index].UsedPool[idxPool];

	if (((nPool<0) || (nPool>=(int8_t)NbrePool)) || (ThreadPoolUserId[nPool]!=UserId)) return(false);

	ThreadWaitEnd[nPool]=false;

#ifdef THREADPOOL_WINDOWS10
    JobsRunning[nPool]=false;
    InterlockedExchange(JobsEnded[nPool],1);
    WakeByAddressAll((PVOID)JobsEnded[nPool]);
#else
    if (out)
    {
        JobsRunning[nPool]=false;
        SetEvent(JobsEnded[nPool]);
    }
#endif

	return(out);
}


bool ThreadPoolInterface::GetThreadPoolStatus(uint32_t UserId,int8_t idxPool,int8_t nPool)
{

	if (!CSectionOk) return(false);

    EnterCriticalSection(&CriticalSection);

    bool out=false;

    if (Status_Ok && (NbrePool>0))
    {
        if ((UserId==0) || (TabId.size()==0))
        {
            if ((nPool>=0) && (nPool<(int8_t)NbrePool))
                out=ptrPool[nPool]->GetThreadPoolStatus();
        }
        else
        {
            int32_t i=GetUserIdIndex(UserId);

            if ((i==-1) || (TabId[i].NbrePool==0) ||
                (idxPool<0) || (idxPool>=MAX_THREAD_POOL))
            {
                if ((nPool>=0) && (nPool<(int8_t)NbrePool))
                    out=ptrPool[nPool]->GetThreadPoolStatus();
            }
            else
            {
                const int8_t nP=TabId[i].UsedPool[idxPool];

                if ((nP>=0) && (nP<(int8_t)NbrePool) &&
                    (ThreadPoolUserId[nP]==UserId))
                    out=ptrPool[nP]->GetThreadPoolStatus();
            }
        }
    }

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


uint8_t ThreadPoolInterface::GetCurrentThreadAllocated(uint32_t UserId,int8_t idxPool,int8_t nPool)
{
    if (!CSectionOk) return(0);

    EnterCriticalSection(&CriticalSection);

    uint8_t out=0;

    if (Status_Ok && (NbrePool>0))
    {
        if ((UserId==0) || (TabId.size()==0))
        {
            if ((nPool>=0) && (nPool<(int8_t)NbrePool))
                out=ptrPool[nPool]->GetCurrentThreadAllocated();
        }
        else
        {
            int32_t i=GetUserIdIndex(UserId);

            if ((i==-1) || (TabId[i].NbrePool==0) ||
                (idxPool<0) || (idxPool>=MAX_THREAD_POOL))
            {
                if ((nPool>=0) && (nPool<(int8_t)NbrePool))
                    out=ptrPool[nPool]->GetCurrentThreadAllocated();
            }
            else
            {
                const int8_t nP=TabId[i].UsedPool[idxPool];

                if ((nP>=0) && (nP<(int8_t)NbrePool))
                    out=ptrPool[nP]->GetCurrentThreadAllocated();
            }
        }
    }

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


uint8_t ThreadPoolInterface::GetCurrentThreadUsed(uint32_t UserId,int8_t idxPool,int8_t nPool)
{
    if (!CSectionOk) return(0);

    EnterCriticalSection(&CriticalSection);

    uint8_t out=0;

    if (Status_Ok && (NbrePool>0))
    {
        if ((UserId==0) || (TabId.size()==0))
        {
            if ((nPool>=0) && (nPool<(int8_t)NbrePool))
                out=ptrPool[nPool]->GetCurrentThreadUsed();
        }
        else
        {
            int32_t i=GetUserIdIndex(UserId);

            if ((i==-1) || (TabId[i].NbrePool==0) ||
                (idxPool<0) || (idxPool>=MAX_THREAD_POOL))
            {
                if ((nPool>=0) && (nPool<(int8_t)NbrePool))
                    out=ptrPool[nPool]->GetCurrentThreadUsed();
            }
            else
            {
                const int8_t nP=TabId[i].UsedPool[idxPool];

                if ((nP>=0) && (nP<(int8_t)NbrePool))
                    out=ptrPool[nP]->GetCurrentThreadUsed();
            }
        }
    }

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


bool ThreadPoolInterface::EnableAllowSeveral(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowSeveral=true;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::DisableAllowSeveral(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowSeveral=false;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::IsAllowedSeveral(uint32_t UserId)
{
    if ((!CSectionOk) || (UserId==0)) return(false);

    EnterCriticalSection(&CriticalSection);

    bool out=false;

    if (Status_Ok && (NbrePool>0) && (TabId.size()>0))
    {
        int32_t i=GetUserIdIndex(UserId);

        if (i!=-1) out=TabId[i].AllowSeveral;
    }

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


bool ThreadPoolInterface::EnableWaitonRequest(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowWaiting=true;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::DisableWaitonRequest(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowWaiting=false;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::EnableTimeOutonRequest(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowTimeOut=true;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::DisableTimeOutonRequest(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowTimeOut=false;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::EnableRetryMaxonRequest(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowRetryMax=true;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::DisableRetryMaxonRequest(uint32_t UserId)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if (i!=-1) TabId[i].AllowRetryMax=false;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::ConfigureTimeOutValue(uint32_t UserId, DWORD dwMilliseconds)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if ((i!=-1) && (dwMilliseconds!=INFINITE)) TabId[i].TimeOut=dwMilliseconds;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


bool ThreadPoolInterface::ConfigureRetryMaxValue(uint32_t UserId, uint8_t NbreMax)
{
	if ((!Status_Ok) || (UserId==0)) return(false);

	EnterCriticalSection(&CriticalSection);

	if ((!Status_Ok) || (NbrePool==0) || (TabId.size()==0))
	{
		LeaveCriticalSection(&CriticalSection);
		return(false);
	}

	bool ok=true;
	int32_t i=GetUserIdIndex(UserId);

	if ((i!=-1) && (NbreMax!=0)) TabId[i].RetryMax=NbreMax;
	else ok=false;

	LeaveCriticalSection(&CriticalSection);

	return(ok);
}


int8_t ThreadPoolInterface::GetPoolAllocated(uint32_t UserId)
{
    if ((!CSectionOk) || (UserId==0)) return(-1);

    EnterCriticalSection(&CriticalSection);

    int8_t out=-1;

    if (Status_Ok && (NbrePool>0) && (TabId.size()>0))
    {
        int32_t i=GetUserIdIndex(UserId);

        if (i!=-1) out=TabId[i].NbrePool;
    }

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


int8_t ThreadPoolInterface::GetPoolNumber(uint32_t UserId,int8_t idxPool)
{
    if ((!CSectionOk) || (UserId==0) || (idxPool<0) || (idxPool>=MAX_THREAD_POOL)) return(-1);

    EnterCriticalSection(&CriticalSection);

    int8_t valret=-1;

    if (Status_Ok && (NbrePool>0) && (TabId.size()>0))
    {
        int32_t i=GetUserIdIndex(UserId);

        if (i!=-1)
        {
            int8_t nPool=TabId[i].UsedPool[idxPool];

            if ((nPool>=0) && (nPool<(int8_t)NbrePool))
                valret=nPool;
        }
    }

    LeaveCriticalSection(&CriticalSection);

    return(valret);
}


int8_t ThreadPoolInterface::GetPoolIndex(uint32_t UserId,int8_t nPool)
{
    if ((!CSectionOk) || (UserId==0) || (nPool<0)) return(-1);

    EnterCriticalSection(&CriticalSection);

    int8_t valret=-1;

    if (Status_Ok && (NbrePool>0) && (TabId.size()>0) && (nPool<(int8_t)NbrePool))
    {
        int32_t i=GetUserIdIndex(UserId);

        if (i!=-1)
        {
            if (TabId[i].NbrePool>0)
            {
                int8_t j=0;

                while ((j<MAX_THREAD_POOL) &&
                    (TabId[i].UsedPool[j]!=nPool)) j++;

                if (j<MAX_THREAD_POOL) valret=j;
            }
        }
    }

    LeaveCriticalSection(&CriticalSection);

    return(valret);
}


uint16_t ThreadPoolInterface::GetLogicalCPUNumber(void)
{
    if (!CSectionOk) return(0);

    EnterCriticalSection(&CriticalSection);

    const uint16_t out = (Status_Ok && (NbrePool>0)) ? ptrPool[0]->GetLogicalCPUNumber():0;

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


uint16_t ThreadPoolInterface::GetPhysicalCoreNumber(void)
{
    if (!CSectionOk) return(0);

    EnterCriticalSection(&CriticalSection);

    const uint16_t out = (Status_Ok && (NbrePool>0)) ? ptrPool[0]->GetPhysicalCoreNumber():0;

    LeaveCriticalSection(&CriticalSection);

    return(out);
}


int8_t ThreadPoolInterface::GetCurrentPoolCreated(void)
{
    if (!CSectionOk) return(-1);

    EnterCriticalSection(&CriticalSection);

    const int8_t out=(Status_Ok) ? NbrePool:-1;

    LeaveCriticalSection(&CriticalSection);

    return(out);
}
