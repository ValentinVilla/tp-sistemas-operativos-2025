#ifndef MASTER_H_
#define MASTER_H_

#include "gestor_master.h"
#include "inicializar_estructuras.h"

void esperar_query();
void* atender_master_query_control(void* socket_ptr_arg);


#endif