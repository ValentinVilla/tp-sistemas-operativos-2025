#include <utils/utils.h>

int iniciar_servidor(t_log *logger, const char *name, char *puerto)
{
	int socket_servidor;
	struct addrinfo hints, *servinfo;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;  // Solo IPv4
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;

	getaddrinfo(NULL, puerto, &hints, &servinfo);

	bool conecto = false;

	for (struct addrinfo *p = servinfo; p != NULL; p = p->ai_next)
	{
		socket_servidor = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
		if (socket_servidor == -1)
			continue;

		int enable = 1;
		if (setsockopt(socket_servidor, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(int)) < 0)
		{
			close(socket_servidor);
			log_error(logger, "setsockopt(SO_REUSEADDR) failed");
			continue;
		}

		if (bind(socket_servidor, p->ai_addr, p->ai_addrlen) == -1)
		{
			close(socket_servidor);
			continue;
		}
		conecto = true;
		break;
	}
	if (!conecto)
	{
		free(servinfo);
		return 0;
	}
	listen(socket_servidor, SOMAXCONN);
	log_info(logger, "Servidor escuchando en %s:%s", name, puerto);

	freeaddrinfo(servinfo);
	return socket_servidor;
}


int esperar_cliente(t_log* logger, const char* name, int socket_servidor) {
    struct sockaddr_in dir_cliente;
    socklen_t tam_direccion = sizeof(struct sockaddr_in);

    int socket_cliente = accept(socket_servidor, (void*) &dir_cliente, &tam_direccion);

    if (socket_cliente == -1) {
        log_error(logger, "Fallo al aceptar cliente en %s (posiblemente no hay conexiones pendientes o el socket se cerró)", name);
        return -1;
    }

    log_info(logger, "Cliente conectado (a %s)\n", name);

    return socket_cliente;
}

t_buffer* recv_buffer(int socket_cliente)
{
	t_buffer* unBuffer = malloc(sizeof(t_buffer));

	if(recv(socket_cliente, &(unBuffer->size), sizeof(int), MSG_WAITALL) > 0){
		unBuffer->stream = malloc(unBuffer->size);

		if(recv(socket_cliente, unBuffer->stream, unBuffer->size, MSG_WAITALL) > 0){
			return unBuffer;
		}else{
			perror("Error al recibir el void* del buffer de la conexion");
			exit(EXIT_FAILURE);
		}
	}else{
		perror("Error al recibir el tamanio del buffer de la conexion");
		exit(EXIT_FAILURE);
	}
	

	return unBuffer;
}

int crear_conexion(t_log* logger, const char* server_name, char* ip, char* puerto) {
    struct addrinfo hints, *servinfo;

    // Init de hints
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;  // Solo IPv4
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    // Recibe addrinfo
    getaddrinfo(ip, puerto, &hints, &servinfo);

    // Crea un socket con la informacion recibida (del primero, suficiente)
    int socket_cliente = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);

    // Fallo en crear el socket
    if(socket_cliente == -1) {
        log_error(logger, "Error creando el socket para %s:%s", ip, puerto);
        return 0;
    }

    // Error conectando
    if(connect(socket_cliente, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
        log_error(logger, "Error al conectar (a %s)\n", server_name);
        freeaddrinfo(servinfo);
        return 0;
    } else
        log_info(logger, "Cliente conectado en %s:%s (a %s)\n", ip, puerto, server_name);

    freeaddrinfo(servinfo);

    return socket_cliente;
}

//BUFFER//

t_buffer* crear_buffer()
{
	t_buffer* unBuffer = malloc(sizeof(t_buffer));
	unBuffer->size = 0;
	unBuffer->stream = NULL;
	return unBuffer;
}

void add_to_buffer(t_buffer* unBuffer, void* new_stream, int new_size)
{
	if(unBuffer->size == 0){
		unBuffer->stream = malloc(sizeof(int) + new_size);
		memcpy(unBuffer->stream, &new_size, sizeof(int));
		memcpy(unBuffer->stream + sizeof(int), new_stream, new_size);
	}else{
		unBuffer->stream = realloc(unBuffer->stream, unBuffer->size + sizeof(int) + new_size);
		memcpy(unBuffer->stream + unBuffer->size, &new_size, sizeof(int));
		memcpy(unBuffer->stream + unBuffer->size + sizeof(int), new_stream, new_size);
	}
	
	unBuffer->size += sizeof(int);
	unBuffer->size += new_size;
}

void add_int_to_buffer(t_buffer* unBuffer, int int_value){
	add_to_buffer(unBuffer, &int_value, sizeof(int));
}

void add_uint32_to_buffer(t_buffer* unBuffer, uint32_t uint32_value){
	add_to_buffer(unBuffer, &uint32_value, sizeof(uint32_t));
}

void add_string_to_buffer(t_buffer* unBuffer, char* string_value){
	add_to_buffer(unBuffer, string_value, strlen(string_value) + 1);
}

void* extraer_de_buffer(t_buffer* unBuffer){
	if(unBuffer->size == 0){
		perror("\n[ERROR] Al intentar extraer un contenido de un buffer vacio\n");
		exit(EXIT_FAILURE);
	}

	if(unBuffer->size < 0){
		perror("\n[ERROR] size negativo\n");
		exit(EXIT_FAILURE);
	}

	int ext_size;
	memcpy(&ext_size, unBuffer->stream, sizeof(int));
	void* ext_stream = malloc(ext_size);
	memcpy(ext_stream, unBuffer->stream + sizeof(int), ext_size);

	int new_size = unBuffer->size - sizeof(int) - ext_size;
	if(new_size == 0){
		unBuffer->size = 0;
		free(unBuffer->stream);
		unBuffer->stream = NULL;
		return ext_stream;
	}

	if(new_size < 0){
		perror("\n[ERROR] buffer con tamanio negativo");
		exit(EXIT_FAILURE);
	}

	void* new_stream = malloc(new_size);
	memcpy(new_stream, unBuffer->stream + sizeof(int) + ext_size, new_size);
	free(unBuffer->stream);
	unBuffer->size = new_size;
	unBuffer->stream = new_stream;

	return ext_stream;
}

int extraer_int_de_buffer(t_buffer* unBuffer){
	int* ext_int = extraer_de_buffer(unBuffer);
	int value = *ext_int;
	free(ext_int);
	return value;
}

char* extraer_string_de_buffer(t_buffer* unBuffer){
	char* ext_string = extraer_de_buffer(unBuffer);
	return ext_string;
}

uint32_t extraer_uint32_de_buffer(t_buffer* unBuffer){
	uint32_t* ext_uint32 = extraer_de_buffer(unBuffer);
	uint32_t value = *ext_uint32;
	free(ext_uint32);
	return value;
}


//PAQUETE//

t_paquete* crear_paquete(op_code code, t_buffer* unBuffer){

	t_paquete* unPaquete = malloc(sizeof(t_paquete));
	unPaquete->codigo_operacion = code;
	unPaquete->buffer = unBuffer;
	return unPaquete;
}

void* serializar_paquete(t_paquete* paquete, int bytes)
{
	void * magic = malloc(bytes);
	int desplazamiento = 0;

	memcpy(magic + desplazamiento, &(paquete->codigo_operacion), sizeof(int));
	desplazamiento+= sizeof(int);
	memcpy(magic + desplazamiento, &(paquete->buffer->size), sizeof(int));
	desplazamiento+= sizeof(int);
	memcpy(magic + desplazamiento, paquete->buffer->stream, paquete->buffer->size);
	desplazamiento+= paquete->buffer->size;

	return magic;
}

void enviar_paquete(t_paquete* paquete, int socket_cliente)
{
	//int bytes = malloc (sizeof(int));
	int bytes = paquete->buffer->size + 2*sizeof(int);
	void* a_enviar = serializar_paquete(paquete, bytes);

	send(socket_cliente, a_enviar, bytes, 0);

	free(a_enviar);
}