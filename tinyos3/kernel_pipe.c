#include "tinyos.h"
#include "kernel_proc.h"
#include "kernel_streams.h"
#include "util.h"
#include "kernel_cc.h"
#include "kernel_sched.h"

int do_nothing(){
  return -1;
}

void* do_nothing_pt(){
	return NULL;
}

//Function to copy from buffer buf with size n and write to a pipe 

int pipe_write(void* pipecb_t, const char *buf, unsigned int n){

  pipe_cb* pipecb = (pipe_cb*)pipecb_t;

  //Initialize buffer counter
  int i;
  
  //Check if the reader is activated
  if(pipecb->reader==NULL)
    return -1;

  //Wait until new data is read from the pipe
  while(pipecb->empty_slots == 0)
    kernel_wait(&pipecb->has_space, SCHED_USER);

  for(i=0; i<n; i++){

    //Store byte from our given buffer to the pipe_CB buffer
    pipecb->BUFFER[pipecb->w_position] = buf[i];
  
    //When writer pointer reaches end of buffer, cycle to the beginning else increase w_position
    if(pipecb->w_position == PIPE_BUFFER_SIZE-1)
      pipecb->w_position=0; 
    else
      pipecb->w_position++;

    pipecb->empty_slots = pipecb->empty_slots - 1;
    
    //In case everything is written to the pipe before exiting the loop
    if(pipecb->empty_slots == 0){
      //Signal for data and return number of read characters
      kernel_broadcast(&pipecb->has_data);
      return i+1;
    }
 }
 //Signal for data if buf is full and return number of read characters
 kernel_broadcast(&pipecb->has_data);
 return i;
 
}

//Function to read from a pipe and copy to buffer buf with size n

int pipe_read(void* pipecb_t, char* buf, unsigned int n){

  pipe_cb* pipecb = (pipe_cb*)pipecb_t;
  int i;  //Counter

  //Reader has exited
  if(pipecb->reader == NULL)  
    return -1;

  //Pipe buffer is empty and writer has exited
  if(pipecb->empty_slots==PIPE_BUFFER_SIZE && pipecb->writer==NULL) 
    return 0;

  //Wait for characters to be written
  while(pipecb->empty_slots==PIPE_BUFFER_SIZE)  
	 kernel_wait(&pipecb->has_data, SCHED_USER);

  //Read up to n characters
  for(i=0; i<n; i++){  
     
   buf[i] = pipecb->BUFFER[pipecb->r_position];    
   
   //Set read position to 0, if it reaches the end 
	 if(pipecb->r_position==PIPE_BUFFER_SIZE-1)
		  pipecb->r_position=0;    
   //Else, increase read position 
	 else
		  pipecb->r_position++;    
	
	 pipecb->empty_slots++;      

   //In case everything is read from the pipe before exiting the loop
	 if(pipecb->empty_slots==PIPE_BUFFER_SIZE){   
      //Signal empty space and return number of read characters
		  kernel_broadcast(&pipecb->has_space);     
		  return i+1;                               
	 }
  } 
  
  //Signal empty space if buf is full and return number of read characters
  kernel_broadcast(&pipecb->has_space);    
  return i;                                
}

int pipe_writer_close(void* _pipecb){
    pipe_cb* pipeCB = (pipe_cb*)_pipecb;
    
    if(pipeCB == NULL)   
        return -1;

    //Close the writer
    pipeCB->writer = NULL;  

  //When the writer closes, inform the reader to start reading
  if(pipeCB->reader != NULL)   
      kernel_broadcast(&pipeCB->has_data);

  //If the reader is closed, free the pipe
  if (pipeCB->reader == NULL)  
      free(pipeCB);
    
  return 0;
}

int pipe_reader_close(void* _pipecb){
    pipe_cb* pipeCB = (pipe_cb*)_pipecb;

    if(pipeCB == NULL)   
        return -1;

    //Close the reader
    pipeCB->reader = NULL;  

    //When the reader closes, inform the writer to stop writing
    if(pipeCB->writer != NULL)   
      kernel_broadcast(&pipeCB->has_space);

    //If the writer is closed, free the pipe
    if(pipeCB->writer == NULL)  
        free(pipeCB);

    return 0;
}

//Read & Write file operators for pipes

static file_ops reader_file_ops = {
  .Open = do_nothing_pt,
  .Read = pipe_read,
  .Write = do_nothing,
  .Close = pipe_reader_close
};

static file_ops writer_file_ops = {
  .Open = do_nothing_pt,
  .Read = do_nothing,
  .Write = pipe_write,
  .Close = pipe_writer_close
};

pipe_cb* initialize_pipe_cb(){
 
  //Assign memory to pipecb
  pipe_cb* pipecb = (pipe_cb*)xmalloc(sizeof(pipe_cb)); 

  //Initialize reader & writer 
  pipecb->reader = NULL;
  pipecb->writer = NULL;

  //Initialize Conditions 
  pipecb->has_data = COND_INIT;
  pipecb->has_space = COND_INIT;

  //Initialize counters & pipe pointers
  pipecb->w_position = 0;
  pipecb->r_position = 0;
  pipecb->empty_slots = PIPE_BUFFER_SIZE;

  //Return to sys_Pipe
  return pipecb;
}

int sys_Pipe(pipe_t* pipe){

  Fid_t fid[2];
  FCB* fcb[2];
  
  //Initialize the pipe
  pipe_cb* pipecb = initialize_pipe_cb();
  
  //Get fcb & fid values
  if(!FCB_reserve(2, fid, fcb))
    return -1; 

  pipe->read = fid[0];
  pipe->write = fid[1];

  //Assign FCB values to pipe ends
  pipecb->reader = fcb[0];
  pipecb->writer = fcb[1];

  //Connect the pipe & fcbs on the other end
  pipecb->reader->streamfunc = &reader_file_ops;
  pipecb->writer->streamfunc = &writer_file_ops;

  pipecb->reader->streamobj = pipecb;
  pipecb->writer->streamobj = pipecb;
  
  return 0;

}
	
