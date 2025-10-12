<<<<<<< HEAD
#include <utils/hello.h>
=======
#include "query_control.h"
>>>>>>> origin/avanzes_worker

int main(int argc, char *argv[])
{
    procesar_argumentos(argc, argv);
    
    iniciar_qc(archivo_config);
    
    conectar_al_master();
    
    enviar_solicitud_query();
    
    procesar_mensajes_master();
    
    log_info(qc_logger, "Query Control finalizando");
    
    return 0;
}
