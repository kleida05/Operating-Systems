
#include <assert.h>
#include "kernel_cc.h"
#include "kernel_proc.h"
#include "kernel_streams.h"


/* 
 The process table and related system calls:
 - Exec
 - Exit
 - WaitPid
 - GetPid
 - GetPPid

 */

static file_ops procinfo_ops = {
  .Open = procinfo_open,
  .Read = procinfo_read,
  .Write = procinfo_write,
  .Close = procinfo_close
};

/* The process table */
PCB PT[MAX_PROC];
unsigned int process_count;

PCB* get_pcb(Pid_t pid)
{
  return PT[pid].pstate==FREE ? NULL : &PT[pid];
}

Pid_t get_pid(PCB* pcb)
{
  return pcb==NULL ? NOPROC : pcb-PT;
}

/* Initialize a PCB */
static inline void initialize_PCB(PCB* pcb)
{
  pcb->pstate = FREE;
  pcb->argl = 0;
  pcb->args = NULL;

  for(int i=0;i<MAX_FILEID;i++)
    pcb->FIDT[i] = NULL;

  rlnode_init(& pcb->children_list, NULL);
  rlnode_init(& pcb->exited_list, NULL);
  rlnode_init(& pcb->children_node, pcb);
  rlnode_init(& pcb->exited_node, pcb);
  pcb->child_exit = COND_INIT;
}


static PCB* pcb_freelist;

void initialize_processes()
{
  /* initialize the PCBs */
  for(Pid_t p=0; p<MAX_PROC; p++) {
    initialize_PCB(&PT[p]);
  }

  /* use the parent field to build a free list */
  PCB* pcbiter;
  pcb_freelist = NULL;
  for(pcbiter = PT+MAX_PROC; pcbiter!=PT; ) {
    --pcbiter;
    pcbiter->parent = pcb_freelist;
    pcb_freelist = pcbiter;
  }

  process_count = 0;

  /* Execute a null "idle" process */
  if(Exec(NULL,0,NULL)!=0)
    FATAL("The scheduler process does not have pid==0");
}


/*
  Must be called with kernel_mutex held
*/
PCB* acquire_PCB()
{
  PCB* pcb = NULL;

  if(pcb_freelist != NULL) {
    pcb = pcb_freelist;
    pcb->pstate = ALIVE;
    pcb_freelist = pcb_freelist->parent;
    process_count++;
  }

  return pcb;
}

/*
  Must be called with kernel_mutex held
*/
void release_PCB(PCB* pcb)
{
  pcb->pstate = FREE;
  pcb->parent = pcb_freelist;
  pcb_freelist = pcb;
  process_count--;
}


/*
 *
 * Process creation
 *
 */

/*
	This function is provided as an argument to spawn,
	to execute the main thread of a process.
*/
void start_main_thread()
{
  int exitval;

  Task call =  CURPROC->main_task;
  int argl = CURPROC->argl;
  void* args = CURPROC->args;

  exitval = call(argl,args);
  Exit(exitval);
}

/* This function is provided as an argument to spawnthread in CreateThread 
to create a new thread */
void start_other_thread()
{
  int exitval;
      
  Task call = cur_thread()->ptcb->task;
  int argl = cur_thread()->ptcb->argl;
  void* args = cur_thread()->ptcb->args;

  exitval = call(argl,args);
  sys_ThreadExit(exitval);
}


/*
	System call to create a new process.
 */
Pid_t sys_Exec(Task call, int argl, void* args)
{
  PCB *curproc, *newproc;
  
  /* The new process PCB */
  newproc = acquire_PCB();

  if(newproc == NULL) goto finish;  /* We have run out of PIDs! */

  if(get_pid(newproc)<=1) {
    /* Processes with pid<=1 (the scheduler and the init process) 
       are parentless and are treated specially. */
    newproc->parent = NULL;
  }
  else
  {
    /* Inherit parent */
    curproc = CURPROC;

    /* Add new process to the parent's child list */
    newproc->parent = curproc;
    rlist_push_front(& curproc->children_list, & newproc->children_node);

    /* Inherit file streams from parent */
    for(int i=0; i<MAX_FILEID; i++) {
       newproc->FIDT[i] = curproc->FIDT[i];
       if(newproc->FIDT[i])
          FCB_incref(newproc->FIDT[i]);
    }
  }


  /* Set the main thread's function */
  newproc->main_task = call;

  /* Copy the arguments to new storage, owned by the new process */
  newproc->argl = argl;
  if(args!=NULL) {
    newproc->args = malloc(argl);
    memcpy(newproc->args, args, argl);
  }
  else
    newproc->args=NULL;

  /* 
    Create and wake up the thread for the main function. This must be the last thing
    we do, because once we wakeup the new thread it may run! so we need to have finished
    the initialization of the PCB.
   */
  if(call != NULL) {

    //Create the first TCB of the current process with start_main_thread as an arguement in spawn_thread
    newproc->main_thread = spawn_thread(newproc, start_main_thread);

    //PTCB memory allocation and initialization
    PTCB* ptcb = (PTCB*)xmalloc(sizeof(PTCB));
    
    ptcb->task = newproc->main_task;
    ptcb->argl = newproc->argl;
    ptcb->args = newproc->args;
    ptcb->detached = 0;
    ptcb->exited = 0;
    ptcb->refcount = 0;
    ptcb->exit_cv = COND_INIT;

    newproc->main_thread->ptcb = ptcb;

    //PTCB list and PTCB node initialization
    rlnode_init(&newproc->ptcb_list,newproc); 
    rlnode_init(&ptcb-> ptcb_list_node,ptcb); 

    //Add the PTCB node to the PTCB list of PCB
    rlist_push_back(&newproc->ptcb_list,&ptcb->ptcb_list_node); 

    newproc-> thread_count++;

    //Wake up TCB
    wakeup(newproc->main_thread);
  }


finish:
  return get_pid(newproc);
}


/* System call */
Pid_t sys_GetPid()
{
  return get_pid(CURPROC);
}


Pid_t sys_GetPPid()
{
  return get_pid(CURPROC->parent);
}


static void cleanup_zombie(PCB* pcb, int* status)
{
  if(status != NULL)
    *status = pcb->exitval;

  rlist_remove(& pcb->children_node);
  rlist_remove(& pcb->exited_node);

  release_PCB(pcb);
}


static Pid_t wait_for_specific_child(Pid_t cpid, int* status)
{

  /* Legality checks */
  if((cpid<0) || (cpid>=MAX_PROC)) {
    cpid = NOPROC;
    goto finish;
  }

  PCB* parent = CURPROC;
  PCB* child = get_pcb(cpid);
  if( child == NULL || child->parent != parent)
  {
    cpid = NOPROC;
    goto finish;
  }

  /* Ok, child is a legal child of mine. Wait for it to exit. */
  while(child->pstate == ALIVE)
    kernel_wait(& parent->child_exit, SCHED_USER);
  
  cleanup_zombie(child, status);
  
finish:
  return cpid;
}


static Pid_t wait_for_any_child(int* status)
{
  Pid_t cpid;

  PCB* parent = CURPROC;

  /* Make sure I have children! */
  int no_children, has_exited;
  while(1) {
    no_children = is_rlist_empty(& parent->children_list);
    if( no_children ) break;

    has_exited = ! is_rlist_empty(& parent->exited_list);
    if( has_exited ) break;

    kernel_wait(& parent->child_exit, SCHED_USER);    
  }

  if(no_children)
    return NOPROC;

  PCB* child = parent->exited_list.next->pcb;
  assert(child->pstate == ZOMBIE);
  cpid = get_pid(child);
  cleanup_zombie(child, status);

  return cpid;
}


Pid_t sys_WaitChild(Pid_t cpid, int* status)
{
  /* Wait for specific child. */
  if(cpid != NOPROC) {
    return wait_for_specific_child(cpid, status);
  }
  /* Wait for any child */
  else {
    return wait_for_any_child(status);
  }

}


void sys_Exit(int exitval)   
{
  PCB *curproc = CURPROC;  /* cache for efficiency */

  /* First, store the exit status */
  curproc->exitval = exitval;

  /* 
    Here, we must check that we are not the init task. 
    If we are, we must wait until all child processes exit. 
   */
  if(get_pid(curproc)==1) {

    while(sys_WaitChild(NOPROC,NULL)!=NOPROC);

  }

  sys_ThreadExit(exitval);
}

//Copy the data from the process to procinfo for reading
void grab_ProcessInfo(procinfo* procinfo, PCB* pcb) {

  if (pcb->pstate == ALIVE)
    procinfo->alive = 1;
  else if (pcb->pstate == ZOMBIE)
    procinfo->alive = 0;

  procinfo->main_task = pcb->main_task;
  procinfo->thread_count = pcb->thread_count;

  procinfo->argl = pcb->argl;

  //Copy pcb arguments to procinfo, if there are any
  if (pcb->args != NULL) 
    memcpy(&procinfo->args, pcb->args, procinfo->argl);

  procinfo->pid = get_pid(pcb);
  procinfo->ppid = get_pid(pcb->parent);

}


int procinfo_read(void* procinfo_cb_t, char* buf, unsigned int n) {
 
  procinfo_cb* procinfocb = (procinfo_cb*) procinfo_cb_t;

//Possible errors: no procinfocb, no buffer, or pcb pointer out of bounds
  if (procinfocb == NULL || buf == NULL || procinfocb->pcb_cursor > MAX_PROC-1 || procinfocb->pcb_cursor < 0)
    return -1;

//Cache proc_info
  procinfo proc_info = procinfocb->procinfo;

//Define pcb out of while loop
  PCB* pcb = &PT[procinfocb->pcb_cursor];

//Find relevant pcb from the process table
  while (pcb->pstate == FREE) {
    procinfocb->pcb_cursor++;
    if (procinfocb->pcb_cursor >= MAX_PROC)
        return -1;

    pcb = &PT[procinfocb->pcb_cursor];
  }
  
  //Found pcb, copy info to proc_info 
  grab_ProcessInfo(&proc_info, pcb);

//Copy procinfo data into buffer 
  memcpy(buf, &proc_info, sizeof(proc_info));
  //Point to next pcb
  procinfocb->pcb_cursor++; 

  return sizeof(procinfo);
  }

//Free the procinfo control block
int procinfo_close(void* procinfo_cb_t) {
  
  free((procinfo_cb*) procinfo_cb_t);

  return 0;
}

void* procinfo_open(unsigned int file_id){
  return NULL;
}

int procinfo_write(void* procinfo_cb_t, const char* BUFFER, unsigned int n) {
  return -1;
}

//Initialize process info control block
Fid_t sys_OpenInfo() 
{
  FCB* fcb;
  Fid_t fid;

  //Available file ids exhausted
  if(!FCB_reserve(1, &fid, &fcb)) 
    return NOFILE;

  //Initialization process
  procinfo_cb* procinfocb = (procinfo_cb*) xmalloc(sizeof(procinfo_cb));
  procinfocb->pcb_cursor = 0;

  fcb->streamobj = procinfocb;
  fcb->streamfunc = &procinfo_ops;

  return fid;
}