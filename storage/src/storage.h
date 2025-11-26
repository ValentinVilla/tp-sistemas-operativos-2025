#ifndef STORAGE_H_
#define STORAGE_H_

#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <utils/utils.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/bitarray.h>
#include "fs.h"

// GLOBALES
extern t_log* storage_logger;
extern t_config* storage_config;
extern int socket_servidor;

//ENUMS


// CONFIG
extern char* PUERTO_ESCUCHA;
extern int BLOCK_SIZE;
extern char* PUNTO_MONTAJE;
extern int FS_SIZE;
extern int RETARDO_OPERACION;
extern int RETARDO_ACCESO_BLOQUE;

// BITMAP
extern t_bitarray* g_bitmap;
extern void* g_bitmap_mem;
extern int g_bitmap_fd;
extern int g_tamanio_bitmap;
extern pthread_mutex_t g_bitmap_mutex;


//ESTRUCTURAS
typedef struct {
    int tamanio;
    char** blocks;
    char estado[32];
} metadata_t;

// FUNCIONES
void iniciar_storage(char* archivo_config);
void iniciar_config(char* ruta);
void esperar_conexiones();
void atender_worker(void* arg);
void enviar_respuesta(int respuesta, int socket_cliente, int tipo_operacion);
void enviar_respuesta_con_mensaje(int respuesta, const char* mensaje_error, int socket_cliente, int tipo_operacion);
void liberar_bloque_fisico(int nro_bloque);

#endif