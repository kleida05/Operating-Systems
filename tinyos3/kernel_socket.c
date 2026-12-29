#include "tinyos.h"
#include "kernel_proc.h"
#include "kernel_streams.h"
#include "util.h"
#include "kernel_dev.h"
#include "kernel_cc.h"
#include "kernel_pipe.h"

socket_cb* PORT_MAP[MAX_PORT+1] = {NULL};

int socket_read(void* socket_cb_t, char* buf, unsigned int n){

  socket_cb* socketcb = (socket_cb*)socket_cb_t;

  if(socketcb->type!=SOCKET_PEER) 
	return -1;
	
  // To read we need to be a PEER and have an active pipe 
  if(socketcb->peer_s.read_pipe!=NULL){
	   int read_num = pipe_read(socketcb->peer_s.read_pipe, buf, n); // Call the pipe read function returns number of chars read on success 
	   return read_num;}
  else
	   return -1;

}


int socket_write(void* socket_cb_t, const char *buf, unsigned int n){

	socket_cb* socketcb = (socket_cb*)socket_cb_t;

	if(socketcb->type!=SOCKET_PEER) 
		return -1;

	// To read we need to be a PEER and have an active pipe 
	if(socketcb->peer_s.write_pipe!=NULL){
		int write_num = pipe_write(socketcb->peer_s.write_pipe, buf, n); // Call the write function returns number of chars written on success
		return write_num;}
	else
		return -1;
	
}

int socket_close(void* socket_cb_t){

	socket_cb* socketcb = (socket_cb*)socket_cb_t;

	if(socketcb->refcount==1){	 
		socketcb->refcount--;	
		//We are sleeping in Accept
		if(socketcb->type == SOCKET_LISTENER){ 
			//Free the listener port
			PORT_MAP[socketcb->port] = NULL;
				//Free the request waiting queue for listener
				while(!is_rlist_empty(&socketcb->listener_s.queue))
					rlist_pop_front(&socketcb->listener_s.queue);
				//Signal to any requests waiting
				kernel_broadcast(&socketcb->listener_s.req_available);	
				return 0;
		}
		//We are sleeping in Connect
		else 					
			return 0;
	}
	//There are no connections
	else if(socketcb->refcount==0){	
			//There is just one peer working			
			if(socketcb->type==SOCKET_PEER){		
					//Close the socket's ends of the peer pipes
					if(socketcb->peer_s.write_pipe != NULL){
						pipe_writer_close(socketcb->peer_s.write_pipe);
						socketcb->peer_s.write_pipe = NULL;
					}
					if(socketcb->peer_s.read_pipe != NULL){
						pipe_reader_close(socketcb->peer_s.read_pipe);	
						socketcb->peer_s.read_pipe = NULL;
					}		
					//Free the socket
					free(socketcb);
					return 0;
			}
			//There is just one listener doing nothing
		  else if(socketcb->type==SOCKET_LISTENER){
		  	//Exit the port map and free the socket
				PORT_MAP[socketcb->port] = NULL;
				free(socketcb);
				return 0;
			}
			//There is just one unbound socket doing nothing
			else if(socketcb->type==SOCKET_UNBOUND){
				//Free the socket
				free(socketcb);
				return 0;
			}
		 }
		 return -1;

}


//File operations for sockets
static file_ops socket_file_ops = {
  .Open = do_nothing_pt,
  .Read = socket_read,
  .Write = socket_write,
  .Close = socket_close
};


socket_cb* initialize_socket_cb(){
	
	//Assign memory to socketcb
	socket_cb* socketcb = (socket_cb*)xmalloc(sizeof(socket_cb));
	
	//Initialize values
	socketcb->refcount = 0;
	socketcb->fcb = NULL;
	socketcb->type = SOCKET_UNBOUND;
	socketcb->port = NOPORT;

	return socketcb;
}

Fid_t sys_Socket(port_t port)
{

	//Illegal Port, out of bounds
	if(port<0 || port>MAX_PORT)  
		return NOFILE;

	Fid_t fid;
	FCB* fcb;

	socket_cb* socketcb = initialize_socket_cb();

	//Failed to acquire FCBs & fids
	if(!FCB_reserve(1, &fid, &fcb))  
		return NOFILE;

	socketcb->fcb = fcb;

	socketcb->fcb->streamfunc = &socket_file_ops;
	socketcb->fcb->streamobj = socketcb;

	socketcb->port = port;
	return fid;
}

int sys_Listen(Fid_t sock){

  //Only values from 0 to MAX_FILEID-1 are legal for file descriptors
	if(sock < 0 || sock > MAX_FILEID-1) 
		return -1;

	FCB* fcb = get_fcb(sock);
	
	//Possible causes for error or failure
	if(fcb == NULL || fcb->streamfunc != &socket_file_ops) 
		return -1;

	socket_cb* socketcb = (socket_cb*)fcb->streamobj;

  //Possible causes for error or failure, related to socketcb
	if(socketcb->type != SOCKET_UNBOUND || socketcb->port == NOPORT || PORT_MAP[socketcb->port] != NULL) 
		return -1;

  //Map listener socket to port on table
	PORT_MAP[socketcb->port] = socketcb; 
	socketcb->type = SOCKET_LISTENER;
	
	//Initialize listener_s
	socketcb->listener_s.req_available = COND_INIT;
	rlnode_init(&socketcb->listener_s.queue, NULL);

	return 0;
}


void connect_pipes(socket_cb* request_socket, socket_cb* new_socket){

	request_socket->peer_s.peer = request_socket;
	new_socket->peer_s.peer = new_socket;

  //Initialize socket pipes
	pipe_cb* pipe_one = initialize_pipe_cb();
	pipe_cb* pipe_two = initialize_pipe_cb();

  //Connect read & write ends of each pipe to respective peer
	request_socket->peer_s.read_pipe = pipe_one;
	request_socket->peer_s.write_pipe = pipe_two;

	new_socket->peer_s.read_pipe = pipe_two;
	new_socket->peer_s.write_pipe = pipe_one;

	pipe_one->reader = request_socket->fcb;
	pipe_one->writer = new_socket->fcb;

	pipe_two->reader = new_socket->fcb;
	pipe_two->writer = request_socket->fcb;

  // Set the peer variables
  request_socket->type = SOCKET_PEER;
	new_socket->type = SOCKET_PEER;
}

Fid_t sys_Accept(Fid_t lsock)
{
	//Only values from 0 to MAX_FILEID-1 are legal for file descriptors
	if(lsock<0 || lsock>MAX_FILEID-1) 
		return NOFILE;

	FCB* fcb = get_fcb(lsock);

	//Possible causes for error or failure
	if(fcb==NULL || fcb->streamfunc != &socket_file_ops) 
		return NOFILE;

	socket_cb* socketcb = (socket_cb*)fcb->streamobj;
  
  //Check that it's a listener, so it can accept requests
	if(socketcb->type!=SOCKET_LISTENER) 
		return NOFILE;

	//Increase connection count
	socketcb->refcount++;  

	//Wait for requests from queue
	while(is_rlist_empty(&socketcb->listener_s.queue) && socketcb->refcount==1)
		kernel_wait(&socketcb->listener_s.req_available, SCHED_USER);
	
	//If there are no connections to socket, free it
	if(socketcb->refcount==0){ 
		free(socketcb);
		return NOFILE;
	}

	//Get a request from queue
	rlnode* queue_node = rlist_pop_front(&socketcb->listener_s.queue);
	connection_request* request = (connection_request*)queue_node->obj;
	socket_cb* request_socket = request->peer;
	
	//Initialize the listening/server peer 
	Fid_t new_fid = sys_Socket(socketcb->port);

	//Failed to initialize listening peer
	if(new_fid==NOFILE){
		//Signal CondVar status
		kernel_signal(&request->connected_cv);
		return NOFILE;
	}

	FCB* new_fcb = get_fcb(new_fid);
	socket_cb* new_socketcb = (socket_cb*)new_fcb->streamobj;

	//Create and connect the two sockets with pipes
	connect_pipes(request_socket, new_socketcb);

	//The connection was successful, so signal the CondVar
	request->admitted = 1;
	kernel_signal(&request->connected_cv);
	socketcb->refcount--;
	return new_fid;
	
}

connection_request* initialize_request(socket_cb* socketcb){

	//Allocate memory for the request
	connection_request* request = (connection_request*)xmalloc(sizeof(connection_request));

	//Values initialization
	request->admitted=0;
	request->connected_cv = COND_INIT;
	request->peer=socketcb;

	//Add the request to the queue
	rlnode_init(&request->queue_node, request);
	return request;

}

int sys_Connect(Fid_t sock, port_t port, timeout_t timeout){
	
	if(sock < 0 || sock > MAX_FILEID-1 || port > MAX_PORT || port <= 0)  
		return -1;
	
	socket_cb* lsocketcb = PORT_MAP[port];

	if(lsocketcb == NULL || lsocketcb->type != SOCKET_LISTENER)  
		return -1;

	FCB* fcb = get_fcb(sock);

	if(fcb == NULL || fcb->streamfunc != &socket_file_ops) 
		return -1;
		
	socket_cb* socketcb = (socket_cb*)fcb->streamobj;

	if(socketcb->type != SOCKET_UNBOUND)
		return -1;
  
  //Increase number of connections
	socketcb->refcount++; 
	
	//Create request
	connection_request* request = initialize_request(socketcb);

	//Push request in request_queue of listening socket
	rlist_push_back(&lsocketcb->listener_s.queue, &request->queue_node);

	//Wakeup accept
	kernel_signal(&lsocketcb->listener_s.req_available);

	//Wait until request is admitted or fails
	kernel_timedwait(&request->connected_cv, SCHED_USER, timeout);

  //Keep return value after freeing the request node
	int retVal = request->admitted;
	free(request);
	
	//We've been closed while sleeping
	if(socketcb->refcount==0){
		free(socketcb);
		return retVal-1;
	}else if(socketcb->refcount==1){
		//Decrease number of connections
		socketcb->refcount--;
		return retVal-1;
	}
   return 0;
}


int sys_ShutDown(Fid_t sock, shutdown_mode how)
{
	//Only values from 0 to MAX_FILEID-1 are legal for file descriptors
	if(sock < 0 || sock > MAX_FILEID-1) 
		return -1;

	FCB* fcb = get_fcb(sock);

	if(fcb==NULL || fcb->streamfunc != &socket_file_ops) 
		return -1;

	socket_cb* socketcb = (socket_cb*)fcb->streamobj;

	if(socketcb->type!=SOCKET_PEER) 
		return -1;

//Close & disconnect the pipes
	switch (how) { 
		case SHUTDOWN_READ:
			pipe_reader_close(socketcb->peer_s.read_pipe);
			socketcb->peer_s.read_pipe = NULL;
			break;
		case SHUTDOWN_WRITE:
			pipe_writer_close(socketcb->peer_s.write_pipe);
			socketcb->peer_s.write_pipe = NULL;
			break;
		case SHUTDOWN_BOTH:
			pipe_writer_close(socketcb->peer_s.write_pipe);
			socketcb->peer_s.write_pipe = NULL;
			pipe_reader_close(socketcb->peer_s.read_pipe);
			socketcb->peer_s.read_pipe = NULL;
			break;
		default:
			break;
	}
return 0;

}

