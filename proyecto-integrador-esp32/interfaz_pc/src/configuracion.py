
import customtkinter as ctk
import tkinter as tk
from tkinter import ttk, messagebox
import socket
import threading
import queue
import json
import time
from pathlib import Path
from collections import deque
from matplotlib.figure import Figure
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg


# ============================================================
# CONFIGURACION
# ============================================================

PUERTO_TOSTADOR = 4211
MAX_LINE_LENGTH = 1024
INTERVALO_RECONEXION = 3
MAX_PUNTOS_GRAFICA = 600

BASE_DIR = Path(__file__).resolve().parent
ARCHIVO_PERFILES = BASE_DIR / "perfiles_cafe.json"

BG = "#100D0B"
PANEL = "#211812"
PANEL_ALT = "#302219"
BORDER = "#493326"
TEXT = "#F5E8D8"
MUTED = "#B9A796"
ACCENT = "#D97724"
GREEN = "#35B653"
BLUE = "#4A9ACB"
RED = "#C94B42"

ctk.set_appearance_mode("dark")
ctk.set_default_color_theme("dark-blue")


# ============================================================
# TIPOS DE CAFE
# ============================================================

TIPOS_CAFE = [
    "Arábica",
    "Robusta",
    "Typica",
    "Bourbon",
    "Caturra",
    "Geisha",
    "Catuaí",
    "Mundo Novo"
]


# ============================================================
# PREAJUSTES
# Tiempo total, temperatura de desarrollo de color,
# temperatura de desarrollo final.
# ============================================================

PREAJUSTES_TUESTE = {
    "Arábica": {
        "1": (540, 168, 180),
        "2": (600, 175, 185),
        "3": (660, 180, 188)
    },
    "Robusta": {
        "1": (510, 170, 182),
        "2": (570, 176, 186),
        "3": (630, 182, 189)
    },
    "Typica": {
        "1": (550, 168, 180),
        "2": (610, 174, 185),
        "3": (670, 180, 188)
    },
    "Bourbon": {
        "1": (560, 169, 181),
        "2": (620, 175, 186),
        "3": (680, 181, 189)
    },
    "Caturra": {
        "1": (530, 168, 180),
        "2": (590, 174, 185),
        "3": (650, 180, 188)
    },
    "Geisha": {
        "1": (520, 166, 178),
        "2": (580, 172, 183),
        "3": (640, 178, 187)
    },
    "Catuaí": {
        "1": (540, 169, 181),
        "2": (600, 175, 185),
        "3": (660, 181, 188)
    },
    "Mundo Novo": {
        "1": (570, 170, 182),
        "2": (630, 176, 186),
        "3": (690, 182, 189)
    }
}


NOMBRES_TUESTE = {
    "1": "Tueste claro",
    "2": "Tueste medio",
    "3": "Tueste oscuro"
}


NOMBRES_ETAPAS = {
    "1": "Secado",
    "2": "Desarrollo de color",
    "3": "Desarrollo final"
}


def obtener_preajustes_cafe(tipo):
    configuracion = PREAJUSTES_TUESTE.get(
        tipo,
        PREAJUSTES_TUESTE["Arábica"]
    )

    resultado = {}

    for pid, valores in configuracion.items():
        tiempo_total, temp_color, temp_final = valores

        secado = int(tiempo_total * 0.40)
        color = int(tiempo_total * 0.35)
        desarrollo = tiempo_total - secado - color

        resultado[pid] = [
            {
                "name": "Secado",
                "temperature": 150,
                "seconds": secado
            },
            {
                "name": "Desarrollo de color",
                "temperature": temp_color,
                "seconds": color
            },
            {
                "name": "Desarrollo final",
                "temperature": temp_final,
                "seconds": desarrollo
            }
        ]

    return resultado


def obtener_etapas_proceso(tipo):
    etapas = obtener_preajustes_cafe(tipo)["2"]

    return {
        str(i + 1): [etapa.copy()]
        for i, etapa in enumerate(etapas)
    }


# ============================================================
# ARCHIVO DE PERFILES
# ============================================================

PERFILES_INICIALES = {
    "1": {
        "name": "Tueste claro",
        "description": "Perfil de tueste claro",
        "stages": []
    },
    "2": {
        "name": "Tueste medio",
        "description": "Perfil de tueste medio",
        "stages": []
    },
    "3": {
        "name": "Tueste oscuro",
        "description": "Perfil de tueste oscuro",
        "stages": []
    }
}


def cargar_perfiles():
    if ARCHIVO_PERFILES.exists():
        try:
            with ARCHIVO_PERFILES.open("r", encoding="utf-8") as archivo:
                datos = json.load(archivo)

            if not isinstance(datos, dict):
                raise ValueError("Archivo no válido")

            for pid, perfil in PERFILES_INICIALES.items():
                datos.setdefault(
                    pid,
                    json.loads(json.dumps(perfil))
                )

            return datos

        except (OSError, json.JSONDecodeError, ValueError):
            pass

    datos = json.loads(json.dumps(PERFILES_INICIALES))
    guardar_perfiles(datos)
    return datos


def guardar_perfiles(perfiles):
    ARCHIVO_PERFILES.parent.mkdir(
        parents=True,
        exist_ok=True
    )

    temporal = ARCHIVO_PERFILES.with_suffix(".tmp")

    with temporal.open("w", encoding="utf-8") as archivo:
        json.dump(
            perfiles,
            archivo,
            ensure_ascii=False,
            indent=2
        )

    temporal.replace(ARCHIVO_PERFILES)


# ============================================================
# COMUNICACION TCP
# ============================================================

