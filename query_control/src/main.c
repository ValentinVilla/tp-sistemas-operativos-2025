#include <utils/utils.h>

int main(int argc, char *argv[])
{
    char *archivo_config = argv[1];
    char *archivo_query = argv[2];
    int prioridad = atoi(argv[3]);

    t_log *qc_logger = log_create("qc.log", "QC", 1, LOG_LEVEL_INFO);
    int socket_qc = crear_conexion(qc_logger, "QC", "127.0.0.1", "9001"); //sacar esto del .config
    log_info(qc_logger, "Todo cheto");


    t_buffer* un_buffer = crear_buffer();
    add_string_to_buffer(un_buffer, archivo_config);
    add_string_to_buffer(un_buffer, archivo_query);
    add_int_to_buffer(un_buffer, prioridad);
    t_paquete* un_paquete = crear_paquete(HANDSHAKE, un_buffer); //poner otro mensaj != a HANDSHAKE y hacer una funcion para todo esto
    enviar_paquete(un_paquete, socket_qc);

    while (1)
    {
    };
    return 0;
}
