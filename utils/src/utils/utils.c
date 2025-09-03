#include <utils/utils.h>

int iniciar_servidor(t_log *logger, const char *name, char *puerto)
{
	t_log* logger_recibido = logger;
	int socket_servidor;
	struct addrinfo hints, *servinfo;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;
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
		perror("Error al recibir el tamaño del buffer de la conexion");
		exit(EXIT_FAILURE);
	}
	

	return unBuffer;
}