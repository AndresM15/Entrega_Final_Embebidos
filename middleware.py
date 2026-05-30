import socket
import json
from supabase import create_client, Client

# --- 1. CONFIGURACIÓN SUPABASE ---
SUPABASE_URL = "https://egeuzdwqfcmgaaazdowa.supabase.co"
SUPABASE_KEY = "sb_publishable_InHCup3hpa5JOKKqJtNXaw_E2Jh3Gcu"
supabase: Client = create_client(SUPABASE_URL, SUPABASE_KEY)

# --- 2. CONFIGURACIÓN DEL SERVIDOR DIRECTO ---
HOST = "0.0.0.0"  
PORT = 1883  

def procesar_rfid(uid_hex):
    print(f"Consultando UID [{uid_hex}] en Supabase...")
    try:
        # CORRECCIÓN 1 Y 2: Ajustado al nombre real de tu tabla y columnas en la nube
        res = supabase.table("telemetria_iot").select("estado").eq("device_id", uid_hex).execute()
        
        if res.data and len(res.data) > 0:
            estado_nube = res.data[0]['estado'] # Esto va a traer algo como "OK:Andres" o "OK:Luis"
            
            if estado_nube.startswith("OK:"):
                nombre = estado_nube.split(":")[1] # Cortamos el texto para sacar solo el nombre
                print(f"OK - ACCESO CONCEDIDO POR CLOUD: {nombre}")
                return f"OK:{nombre}"
            
    except Exception as e:
        print(f"Error en Supabase ({e}). Activando base de datos local de respaldo...")
    
    # === SALVAVIDAS LOCAL EN CASO DE CAÍDA DE RED ===
    if uid_hex == "69795F7D":
        print("OK - ACCESO CONCEDIDO (MODO LOCAL): Andres")
        return "OK:Andres"
        
    print("ERROR - ACCESO DENEGADO")
    return "ERROR"

# Inicializamos el servidor Socket
server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
server.bind((HOST, PORT))
server.listen(5)

print("=== INFRAESTRUCTURA DIRECTA ACTIVA ===")
print(f"Servidor TCP Escuchando en el puerto {PORT}...")
print("Esperando lectura de tarjeta RFID en la maqueta...\n")

while True:
    try:
        conn, addr = server.accept()
        data = conn.recv(1024)
        if data:
            raw_text = data.decode('utf-8', errors='ignore').strip()
            
            if "VALIDAR_RFID" in raw_text:
                try:
                    start_idx = raw_text.find('{')
                    if start_idx != -1:
                        json_data = json.loads(raw_text[start_idx:])
                        uid_detectado = json_data.get("detalles")
                        
                        print(f"Datos recibidos de la maqueta de la IP: {addr[0]}")
                        
                        # Consultamos en Supabase
                        resultado = procesar_rfid(uid_detectado)
                        
                        # Enviamos la respuesta al ESP32
                        conn.sendall((resultado + "\n").encode('utf-8'))
                except Exception as json_err:
                    print(f"Error parseando datos: {json_err}")
        conn.close()
    except KeyboardInterrupt:
        print("\nApagando servidor...")
        break
    except Exception as e:
        print(f"Error en ciclo: {e}")