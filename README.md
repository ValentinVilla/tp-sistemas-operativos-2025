# TP master of files
<div>enunciado: https://docs.google.com/document/d/1mEGwXjwtQzD0T6Pl8gEhgJcmQR_3nmVI6BxukAmumsM/edit?tab=t.0#heading=h.y34p0myzl8o3</div>
<div>pruebas: https://docs.google.com/document/d/1ZK_5ZxZA0PYuC1uaomcghz3bCzollkjo-vx7t6Kb6qI/edit?tab=t.0</div>

## Integrantes
<div>Valentino Talotti</div>
<div>Franco Pacheco</div>
<div>Luca Vallaza</div>
<div>Valentin Villanueva</div>

## Guia Despliegue
<h4>Ya con el Putty conectado a la IP de la VM iniciada, clonar el so-deploy</h4>

```bash
git clone https://github.com/sisoputnfrba/so-deploy.git
cd so-deploy
./deploy.sh -p=worker -c=IP_MASTER=192.168.0.32 -c=IP_STORAGE=192.168.1.159 tp-2025-2c-intenSOs
```
eso es un ejemplo, asi con las demas ...
