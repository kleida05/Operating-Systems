
#include "tinyos.h"
#include "kernel_sched.h"
#include "kernel_proc.h"
#include "kernel_cc.h"

/** 
  @brief Create a new thread in the current process.
  */
Tid_t sys_CreateThread(Task task, int argl, void* args)
{
  assert(task != NULL); 

  //PTCB memory allocation and initialization

  PTCB* ptcb = xmalloc(sizeof(PTCB));
  
  ptcb->task = task;
  ptcb->argl = argl;
  ptcb->args = args;
  ptcb->exited = 0;
  ptcb->detached = 0;
  ptcb->refcount = 0;
  ptcb->exit_cv = COND_INIT;

  //Makes a PTCB node and adds it to the PTCB list of current PCB

  rlnode_init(&ptcb->ptcb_list_node, ptcb);
  rlist_push_back(&CURPROC->ptcb_list, &ptcb->ptcb_list_node);
  CURPROC->thread_count++;

  //Initializes and returns a new TCB

  TCB* tcb = spawn_thread(CURPROC, start_other_thread);
  
  //Connects PTCB and TCB

  ptcb->tcb = tcb;
  tcb->ptcb = ptcb;
  
  assert(CURPROC != NULL && ptcb != NULL && tcb != NULL);

  //Wakes up TCB

  wakeup(tcb);

  return (Tid_t)ptcb;
}

/**
  @brief Return the Tid of the current thread.
 */
Tid_t sys_ThreadSelf()
{
	return (Tid_t) cur_thread()->ptcb;
}

/**
  @brief Join the given thread.
  */
int sys_ThreadJoin(Tid_t tid, int* exitval)
{

  /*Checks for possible errors:
    ->the threads to be joined aren't in the same PCB
    ->the thread given doesn't exist or it is the same as the current thread
    ->the thread given is detached
  */

   if(rlist_find(&CURPROC->ptcb_list,((PTCB*)tid), NULL) == NULL || tid == NOTHREAD || tid == sys_ThreadSelf() || ((PTCB*)tid)->detached == 1)
    return -1;

   ((PTCB*)tid)->refcount++;

   //Current thread waits for the other thread until it is detached or exited

   while(((PTCB*)tid)->detached == 0 && ((PTCB*)tid)->exited == 0){
    kernel_wait(&((PTCB*)tid)->exit_cv, SCHED_USER); 
  }

  //Decrease the counter of the PTCBs that waited for the TCB to exit

  ((PTCB*)tid)->refcount--;

  //Checks for detached thread

  if(((PTCB*)tid)->detached == 1)
    return -1;

  //Store the exit value of the thread that exited to the variable exitval

  if(exitval != NULL)
    *exitval = ((PTCB*)tid)->exitval;

  //Delete thE PTCB that waited for the TCb to exit, unless there are other TCBs to wait for

  if(((PTCB*)tid)->refcount == 0){
    rlist_remove(&((PTCB*)tid)->ptcb_list_node);
    free(((PTCB*)tid));
  }

  return 0;
}

/**
  @brief Detach the given thread.
  */
int sys_ThreadDetach(Tid_t tid)
{
  PTCB* ptcb_detach = (PTCB*) tid;
  
  // If the PTCB doesn't exist in the list of current process 
  // the PTCB that will get detached is exited, the detached failed
  if(rlist_find(&CURPROC->ptcb_list , ptcb_detach, NULL) == NULL || ptcb_detach->exited == 1) 
    return -1;

  // Else set PTCB to detached
  ptcb_detach->detached = 1; 

  // Wakeup all waiting PTCBs                                                  
  kernel_broadcast(&(ptcb_detach->exit_cv));
  return 0;
}


/**
  @brief Terminate the current thread.
  */
void sys_ThreadExit(int exitval)
{
    PCB *curproc = CURPROC;
    TCB* curTCB = cur_thread();
    PTCB* curPTCB = curTCB->ptcb;

    curPTCB->exitval = exitval;
    curPTCB->exited = 1;
    curPTCB->tcb = NULL;

    //One less thread for the current proccess
    curproc->thread_count--;

    //If there are any waiting threads, wake them up
    if(curPTCB->refcount != 0){
      kernel_broadcast(&curPTCB->exit_cv);
    }

    //If current thread is the last thread, do what was previously at sys_Exit()
    
    if(curproc->thread_count == 0){
      if(get_pid(curproc) != 1){
          /* Reparent any children of the exiting process to the 
             initial task */
          PCB* initpcb = get_pcb(1);
          while(!is_rlist_empty(& curproc->children_list)) {
            rlnode* child = rlist_pop_front(& curproc->children_list);
            child->pcb->parent = initpcb;
            rlist_push_front(& initpcb->children_list, child);
          }

          /* Add exited children to the initial task's exited list 
            and signal the initial task */
          if(!is_rlist_empty(& curproc->exited_list)) {
            rlist_append(& initpcb->exited_list, &curproc->exited_list);
            kernel_broadcast(& initpcb->child_exit);
          }

          /* Put me into my parent's exited list */
          rlist_push_front(& curproc->parent->exited_list, &curproc->exited_node);
          kernel_broadcast(& curproc->parent->child_exit);
      }

        assert(is_rlist_empty(& curproc->children_list));
        assert(is_rlist_empty(& curproc->exited_list));


        /* 
          Do all the other cleanup we want here, close files etc. 
        */

        /* Release the args data */
        if(curproc->args) {
          free(curproc->args);
          curproc->args = NULL;
        }

        /* Clean up FIDT */
        for(int i=0;i<MAX_FILEID;i++) {
          if(curproc->FIDT[i] != NULL) {
            FCB_decref(curproc->FIDT[i]);
            curproc->FIDT[i] = NULL;
          }
        }

        /* Disconnect my main_thread */
        curproc->main_thread = NULL;

        /* Now, mark the process as exited. */
        curproc->pstate = ZOMBIE;

    }
  
  /* Bye-bye cruel world */
  kernel_sleep(EXITED, SCHED_USER);
}
