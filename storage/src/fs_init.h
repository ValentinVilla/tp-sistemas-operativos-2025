#ifndef FS_INIT_H_
#define FS_INIT_H_

#include <commons/config.h>
#include <commons/log.h>
#include <commons/bitarray.h>
#include <commons/string.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "storage.h"  // Para las variables globales como el logger y config

// para el bitmap
#include <sys/mman.h>
#include <fcntl.h>

// Funciones principales
void inicializar_filesystem(char* fresh_start);


void crear_directorio_si_no_existe(const char* path);
void crear_bitmap_y_mmapear(const char* path, int cant_bloques);

void limpiar_directorio(const char* path);
void crear_estructura_inicial();
void crear_initial_file();

bool cargar_bitmap(char* path_bitmap, int cant_bloques, t_log* storage_logger);

// Funciones de creación de archivos/bloques
bool crear_bloque_fisico(const char* blockname);


// Variables globales del bitmap (definidas en fs_init.c), deberiamos crear un archivo bitmap pero lo vemos después
extern t_bitarray* g_bitmap;
extern void* g_bitmap_mem;
extern int g_bitmap_fd;
extern int g_tamanio_bitmap;
extern pthread_mutex_t g_bitmap_mutex;


#endif
