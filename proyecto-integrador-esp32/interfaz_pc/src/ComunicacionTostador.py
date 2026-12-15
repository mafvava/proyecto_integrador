import socket
import threading
import queue
import time

from configuracion import MAX_LINE_LENGTH, INTERVALO_RECONEXION, PUERTO_TOSTADOR

class ComunicacionTostador:

    def __init__(self, eventos):
        self.eventos = eventos
        self.socket = None
        self.lock = threading.Lock()
        self.detener = threading.Event()
        self.hilo = None
        self.ip = ""

    def conectar(self, ip):
        self.desconectar()
        self.ip = ip
        self.detener.clear()

        self.hilo = threading.Thread(
            target=self._bucle,
            daemon=True
        )
        self.hilo.start()

    def desconectar(self):
        self.detener.set()

        with self.lock:
            conexion = self.socket
            self.socket = None

        if conexion:
            try:
                conexion.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

            try:
                conexion.close()
            except OSError:
                pass

    def enviar(self, comando):
        if not comando or "\n" in comando or "\r" in comando:
            return False

        if len(comando) > MAX_LINE_LENGTH:
            self.eventos.put((
                "error",
                "El comando supera el límite permitido."
            ))
            return False

        with self.lock:
            conexion = self.socket

            if conexion is None:
                return False

            try:
                conexion.sendall(
                    (comando + "\n").encode("utf-8")
                )
                return True
            except OSError:
                return False

    def _bucle(self):
        while not self.detener.is_set():
            conexion = None

            try:
                self.eventos.put(("conexion", "Conectando"))

                conexion = socket.create_connection(
                    (self.ip, PUERTO_TOSTADOR),
                    timeout=3
                )

                conexion.settimeout(0.5)

                with self.lock:
                    self.socket = conexion

                self.eventos.put(("conexion", "Conectado"))

                # SYNC consulta el estado actual.
                # No inicia ni reinicia el proceso.
                self.enviar("SYNC")

                buffer = b""

                while not self.detener.is_set():
                    try:
                        datos = conexion.recv(1024)

                        if not datos:
                            raise ConnectionError("Conexión cerrada")

                        buffer += datos

                        if len(buffer) > MAX_LINE_LENGTH * 4:
                            raise ConnectionError("Buffer demasiado grande")

                        while b"\n" in buffer:
                            linea, buffer = buffer.split(b"\n", 1)

                            linea = linea.decode(
                                "utf-8",
                                errors="replace"
                            ).strip()

                            if linea:
                                self.eventos.put(("dato", linea))

                    except socket.timeout:
                        continue

            except (OSError, ConnectionError):
                if not self.detener.is_set():
                    self.eventos.put(("conexion", "Desconectado"))

            finally:
                with self.lock:
                    if self.socket is conexion:
                        self.socket = None

                if conexion:
                    try:
                        conexion.close()
                    except OSError:
                        pass

            if not self.detener.is_set():
                time.sleep(INTERVALO_RECONEXION)


# ============================================================
# INTERFAZ PRINCIPAL
# ============================================================

