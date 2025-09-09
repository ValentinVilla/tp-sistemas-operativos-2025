#ifndef CONEXIONES_MASTER_
#define CONEXIONES_MASTER_

#include "gestor_master.h"

void atender_conexion(int qc_socket);
void esperar_conexion();
void manejar_desconexion_qc(query_t* query, int qc_socket);
void manejar_desconexion_worker(t_worker* worker, int worker_socket);

#endif