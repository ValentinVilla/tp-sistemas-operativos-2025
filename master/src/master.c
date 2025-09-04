#include "master.h"

void esperar_query_control() {
    log_info(master_logger, "ESPERANDO COMUNICACION QUERY CONTROL");
    
    while (1) {
        int qc_socket = accept(socket_servidor, NULL, NULL);
        if (qc_socket == -1) {
            log_error(master_logger, "Error al aceptar conexión");
            continue;
        }
        
        log_info(master_logger, "## Query Control Conectado - FD: <%d>", qc_socket);
        
        pthread_t thread;
      
        if (pthread_create(&thread, NULL, (void *)atender_master_query_control, (void *)(intptr_t)qc_socket)) {
            log_error(master_logger, "Error al crear hilo para Query Control");
            close(qc_socket);
        } else {
            pthread_detach(thread);
        }
    }
}

void atender_master_query_control(int socket) 
{
    op_code cop;
    t_buffer *un_buffer;
    t_qc *QC = NULL;
    
    log_info(master_logger, "Atendiendo Query Control en socket %d", socket);
    
    while (1) {
        if (recv(socket, &cop, sizeof(op_code), 0) <= 0) {
            log_info(master_logger, "Query Control desconectado. Socket: %d", socket);
            // aca ponemos que pasa si se desonceta un QC
            break;
        }
        
        log_info(master_logger, "Código de operación recibido del Query Control: %d", cop);
        
        switch (cop) {
            case HANDSHAKE: {
                un_buffer = recv_buffer(socket);

                //para probar que llegue todo bien

                char* archivo_config = extraer_string_de_buffer(un_buffer);
                char* archivo_query = extraer_string_de_buffer(un_buffer);
                int* prioridad = extraer_int_de_buffer(un_buffer);
                

                if (!un_buffer) {
                    log_error(master_logger, "Error al recibir buffer HANDSHAKE del Query Control");
                    break;
                }
                QC = malloc(sizeof(t_qc));
                QC->conectado = true;
                QC->fd = socket;
                //id incremental
                // TODO falta inicializar el id de la query
                log_info(master_logger, "Handshake recibido de Query Control con socket %d", socket);
                log_info(master_logger, "Archvio Config: %s", archivo_config);
                log_info(master_logger, "Archivo Query: %s",archivo_query);
                log_info(master_logger, "Prioridad: %d", prioridad);
                free(un_buffer);
                break;
            };
            default:
                log_warning(master_logger, "Mensaje desconocido del Query Control. Socket: %d", socket);
                break;
        }
    }
    
    if (QC) free(QC);
    close(socket);
    return NULL;
}

int main(int argc, char *argv[])
{
    iniciar_master("master.config");

    socket_servidor = iniciar_servidor(master_logger, "Master Server", PUERTO_ESCUCHA);

    pthread_t hilo_espera_query;

    pthread_create(&hilo_espera_query, NULL, (void *)esperar_query_control, NULL);
    pthread_join(hilo_espera_query,NULL);

    return 0;
}