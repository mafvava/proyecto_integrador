import csv
import math
import os
import sys
import tkinter as tk
from tkinter import ttk, messagebox
from datetime import datetime
from collections import deque
from pathlib import Path

import customtkinter as ctk
from matplotlib.figure import Figure
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg

from configuracion import *
from ComunicacionTostador import ComunicacionTostador

class DashboardHMI:

    def __init__(self, root):
        self.root = root
        self.root.title("TCA | Tostador de Café Automático")

        ancho = min(
            1500,
            max(1100, self.root.winfo_screenwidth() - 60)
        )

        alto = min(
            950,
            max(700, self.root.winfo_screenheight() - 80)
        )

        self.root.geometry(f"{ancho}x{alto}")
        self.root.minsize(1050, 680)
        self.root.configure(fg_color=BG)

        self.eventos = queue.Queue()
        self.comunicacion = ComunicacionTostador(self.eventos)

        self.conectado = False
        self.perfiles = cargar_perfiles()
        self.seleccionados = set()
        self.etapas_seleccionadas = set()

        self.perfiles.setdefault("_tipo_cafe", "Arábica")

        if self.perfiles["_tipo_cafe"] not in TIPOS_CAFE:
            self.perfiles["_tipo_cafe"] = "Arábica"

        tipo = self.perfiles["_tipo_cafe"]

        perfiles_vacios = all(
            not self.perfiles.get(pid, {}).get("stages")
            for pid in ("1", "2", "3")
        )

        if perfiles_vacios:
            preajustes = obtener_preajustes_cafe(tipo)

            for pid in ("1", "2", "3"):
                self.perfiles[pid]["stages"] = [
                    etapa.copy()
                    for etapa in preajustes[pid]
                ]

        # Recuperar las etapas guardadas.
        etapas_guardadas = self.perfiles.get("_etapas_proceso")

        if isinstance(etapas_guardadas, dict):
            self.etapas_proceso = etapas_guardadas
        else:
            self.etapas_proceso = obtener_etapas_proceso(tipo)

        self.perfiles["_etapas_proceso"] = self.etapas_proceso

        try:
            guardar_perfiles(self.perfiles)
        except OSError:
            pass

        self.modo_seleccion = "Etapas del proceso"

        self.transaccion_secuencia = None
        self.timeout_secuencia_id = None
        self.timeout_secuencia_ms = 10000

        self.datos = {}

        self.tiempos = deque(maxlen=MAX_PUNTOS_GRAFICA)
        self.temperaturas = deque(maxlen=MAX_PUNTOS_GRAFICA)
        self.objetivos = deque(maxlen=MAX_PUNTOS_GRAFICA)

        self.inicio_grafica = time.time()

        self.editor_categoria = "proceso"
        self.editor_id = "1"
        self.editor_stage_vars = []
        self.botones_editor = {}

        self._crear_estilos()
        self._crear_interfaz()

        self.root.after(100, self._procesar_eventos)
        self.root.protocol("WM_DELETE_WINDOW", self._cerrar)

    # ========================================================
    # ESTILOS
    # ========================================================

    def _crear_estilos(self):
        estilo = ttk.Style()
        estilo.theme_use("clam")

        estilo.configure(
            "Coffee.Treeview",
            background=PANEL_ALT,
            foreground=TEXT,
            fieldbackground=PANEL_ALT,
            rowheight=39,
            borderwidth=0,
            font=("Segoe UI", 11)
        )

        estilo.configure(
            "Coffee.Treeview.Heading",
            background="#493326",
            foreground=TEXT,
            font=("Segoe UI", 11, "bold"),
            relief="flat",
            padding=(10, 10)
        )

        estilo.map(
            "Coffee.Treeview",
            background=[("selected", "#76502F")],
            foreground=[("selected", "#FFFFFF")]
        )

    # ========================================================
    # ESTRUCTURA GENERAL
    # ========================================================

    def _crear_interfaz(self):
        self.root.grid_columnconfigure(0, weight=1)
        self.root.grid_rowconfigure(1, weight=1)

        self._crear_encabezado()

        self.tabs = ctk.CTkTabview(
            self.root,
            fg_color=BG,
            segmented_button_fg_color=PANEL_ALT,
            segmented_button_selected_color="#8B542B",
            segmented_button_selected_hover_color="#A66531",
            segmented_button_unselected_color=PANEL,
            segmented_button_unselected_hover_color="#493326",
            text_color=TEXT,
            corner_radius=14,
            border_width=1,
            border_color=BORDER
        )

        self.tabs.grid(
            row=1,
            column=0,
            sticky="nsew",
            padx=18,
            pady=(0, 16)
        )

        self.tabs.add("Panel de tostado")
        self.tabs.add("Perfiles y etapas")
        self.tabs.add("Bitácora de eventos")

        self._crear_panel_tostado(
            self.tabs.tab("Panel de tostado")
        )

        self._crear_editor(
            self.tabs.tab("Perfiles y etapas")
        )

        self._crear_bitacora(
            self.tabs.tab("Bitácora de eventos")
        )

        self._cargar_editor()

    def _crear_bitacora(self, parent):
        parent.grid_columnconfigure(0, weight=1)
        parent.grid_rowconfigure(1, weight=1)

        ctk.CTkLabel(
            parent,
            text="REGISTRO DE EVENTOS DEL SISTEMA",
            text_color=TEXT,
            font=ctk.CTkFont(size=17, weight="bold")
        ).grid(
            row=0,
            column=0,
            sticky="w",
            padx=15,
            pady=12
        )

        self.txt_bitacora = ctk.CTkTextbox(
            parent,
            fg_color=PANEL,
            text_color=TEXT,
            font=ctk.CTkFont(size=12),
            wrap="word",
            corner_radius=10
        )
        self.txt_bitacora.grid(
            row=1,
            column=0,
            sticky="nsew",
            padx=12,
            pady=(0, 12)
        )
        self.txt_bitacora.configure(state="disabled")

        botones = ctk.CTkFrame(parent, fg_color="transparent")
        botones.grid(
            row=2,
            column=0,
            sticky="e",
            padx=12,
            pady=(0, 10)
        )

        ctk.CTkButton(
            botones,
            text="Limpiar bitácora",
            width=145,
            command=self._limpiar_bitacora
        ).pack(side="right")

    def _registrar_evento(self, mensaje):
        if not hasattr(self, "txt_bitacora"):
            return

        hora = datetime.now().strftime("%H:%M:%S")
        self.txt_bitacora.configure(state="normal")
        self.txt_bitacora.insert("end", f"[{hora}] {mensaje}\n")
        self.txt_bitacora.see("end")
        self.txt_bitacora.configure(state="disabled")

    def _limpiar_bitacora(self):
        self.txt_bitacora.configure(state="normal")
        self.txt_bitacora.delete("1.0", "end")
        self.txt_bitacora.configure(state="disabled")

    # ========================================================
    # ENCABEZADO
    # ========================================================

    def _crear_encabezado(self):
        header = ctk.CTkFrame(
            self.root,
            fg_color="#1A120E",
            corner_radius=0,
            height=88
        )

        header.grid(row=0, column=0, sticky="ew", pady=(0, 7))
        header.grid_propagate(False)
        header.grid_columnconfigure(1, weight=1)

        ctk.CTkLabel(
            header,
            text="☕",
            font=ctk.CTkFont(size=43),
            text_color="#D58A45"
        ).grid(
            row=0,
            column=0,
            rowspan=2,
            padx=(24, 15)
        )

        ctk.CTkLabel(
            header,
            text="TCA  |  TOSTADOR DE CAFÉ AUTOMÁTICO",
            text_color=TEXT,
            font=ctk.CTkFont(size=23, weight="bold")
        ).grid(
            row=0,
            column=1,
            sticky="sw",
            pady=(15, 0)
        )

        ctk.CTkLabel(
            header,
            text="Sistema de control y supervisión del proceso de tostado",
            text_color=MUTED,
            font=ctk.CTkFont(size=12)
        ).grid(
            row=1,
            column=1,
            sticky="nw",
            pady=(1, 14)
        )

        status = ctk.CTkFrame(header, fg_color="transparent")
        status.grid(row=0, column=2, rowspan=2, padx=22)

        self.lbl_conexion = ctk.CTkLabel(
            status,
            text="● SIN CONEXIÓN",
            text_color=RED,
            font=ctk.CTkFont(size=12, weight="bold")
        )
        self.lbl_conexion.pack(anchor="e", pady=(5, 5))

        conexion_frame = ctk.CTkFrame(
            status,
            fg_color="transparent"
        )
        conexion_frame.pack(anchor="e")

        self.entry_ip = ctk.CTkEntry(
            conexion_frame,
            width=190,
            height=35,
            placeholder_text="IP ESP32 Tostador",
            font=ctk.CTkFont(size=12)
        )
        self.entry_ip.insert(0, "IP_DE_LA_ESP32_TOSTADOR")
        self.entry_ip.pack(side="left", padx=(0, 7))

        self.btn_conectar = ctk.CTkButton(
            conexion_frame,
            text="Conectar",
            width=100,
            height=35,
            corner_radius=9,
            fg_color="#8B542B",
            hover_color="#A66531",
            font=ctk.CTkFont(size=12, weight="bold"),
            command=self._conectar
        )
        self.btn_conectar.pack(side="left")

    # ========================================================
    # PANEL PRINCIPAL
    # ========================================================

    def _crear_panel_tostado(self, parent):
        parent.grid_columnconfigure(0, weight=0, minsize=300)
        parent.grid_columnconfigure(1, weight=1)
        parent.grid_rowconfigure(0, weight=1)

        self.panel_perfiles = ctk.CTkScrollableFrame(
            parent,
            width=300,
            fg_color=PANEL,
            corner_radius=16,
            scrollbar_button_color="#8B542B",
            scrollbar_button_hover_color="#A66531"
        )

        self.panel_perfiles.grid(
            row=0,
            column=0,
            sticky="nsew",
            padx=(0, 10),
            pady=4
        )

        derecha = ctk.CTkFrame(
            parent,
            fg_color="transparent"
        )

        derecha.grid(
            row=0,
            column=1,
            sticky="nsew",
            pady=4
        )

        derecha.grid_columnconfigure(0, weight=1)
        derecha.grid_rowconfigure(0, weight=6, minsize=250)
        derecha.grid_rowconfigure(1, weight=3, minsize=125)
        derecha.grid_rowconfigure(2, weight=0, minsize=54)

        self._crear_lista_perfiles()
        self._crear_grafica(derecha)
        self._crear_panel_inferior(derecha)

    # ========================================================
    # CONFIGURACION DE CARGA
    # ========================================================

    def _crear_lista_perfiles(self):
        p = self.panel_perfiles

        ctk.CTkLabel(
            p,
            text="CONFIGURACIÓN DE CARGA",
            text_color=TEXT,
            font=ctk.CTkFont(size=16, weight="bold")
        ).pack(anchor="w", padx=17, pady=(18, 3))

        ctk.CTkLabel(
            p,
            text="1. Selecciona el tipo de café",
            text_color=MUTED,
            font=ctk.CTkFont(size=12)
        ).pack(anchor="w", padx=17, pady=(10, 5))

        tipo_guardado = self.perfiles.get("_tipo_cafe", "Arábica")
        self.tipo_cafe_var = tk.StringVar(value=tipo_guardado)

        self.combo_tipo_cafe = ctk.CTkOptionMenu(
            p,
            variable=self.tipo_cafe_var,
            values=TIPOS_CAFE,
            height=38,
            corner_radius=9,
            fg_color="#493326",
            button_color="#8B542B",
            button_hover_color="#A66531",
            font=ctk.CTkFont(size=13),
            command=self._seleccionar_tipo_cafe
        )

        self.combo_tipo_cafe.pack(
            fill="x",
            padx=15,
            pady=(0, 16)
        )

        ctk.CTkLabel(
            p,
            text="2. Selecciona el proceso",
            text_color=MUTED,
            font=ctk.CTkFont(size=12)
        ).pack(anchor="w", padx=17, pady=(0, 6))

        self.modo_var = tk.StringVar(
            value="Etapas del proceso"
        )

        self.combo_modo = ctk.CTkSegmentedButton(
            p,
            values=[
                "Etapas del proceso",
                "Nivel de tueste"
            ],
            variable=self.modo_var,
            height=39,
            selected_color="#8B542B",
            selected_hover_color="#A66531",
            unselected_color=PANEL_ALT,
            unselected_hover_color="#493326",
            command=self._cambiar_modo
        )

        self.combo_modo.pack(
            fill="x",
            padx=13,
            pady=(0, 13)
        )

        self.lbl_titulo_seleccion = ctk.CTkLabel(
            p,
            text="3. Selecciona las etapas",
            text_color=TEXT,
            font=ctk.CTkFont(size=14, weight="bold")
        )

        self.lbl_titulo_seleccion.pack(
            anchor="w",
            padx=17,
            pady=(2, 5)
        )

        self.contenedor_opciones = ctk.CTkFrame(
            p,
            fg_color="transparent"
        )

        self.contenedor_opciones.pack(
            fill="x",
            padx=10,
            pady=(0, 10)
        )

        self.profile_vars = {}

        self.lbl_descripcion_modo = ctk.CTkLabel(
            p,
            text="",
            text_color="#D9AA75",
            wraplength=255,
            justify="left",
            font=ctk.CTkFont(size=10)
        )

        self.lbl_descripcion_modo.pack(
            anchor="w",
            padx=17,
            pady=(0, 12)
        )

        ctk.CTkLabel(
            p,
            text="Tiempo de enfriamiento (minutos)",
            text_color=TEXT,
            font=ctk.CTkFont(size=12, weight="bold")
        ).pack(anchor="w", padx=17, pady=(5, 5))

        self.var_enfriamiento = tk.StringVar(value="3")

        self.entry_enfriamiento = ctk.CTkEntry(
            p,
            textvariable=self.var_enfriamiento,
            height=38,
            font=ctk.CTkFont(size=14),
            placeholder_text="Minutos"
        )

        self.entry_enfriamiento.pack(
            fill="x",
            padx=15,
            pady=(0, 8)
        )

        self.lbl_enfriamiento = ctk.CTkLabel(
            p,
            text="Se aplica entre perfiles de tueste.",
            text_color="#D9AA75",
            wraplength=255,
            justify="left",
            font=ctk.CTkFont(size=10)
        )

        self.lbl_enfriamiento.pack(
            anchor="w",
            padx=17,
            pady=(0, 10)
        )

        botones = ctk.CTkFrame(
            p,
            fg_color="transparent"
        )

        botones.pack(
            fill="x",
            padx=13,
            pady=(8, 18)
        )

        ctk.CTkButton(
            botones,
            text="Editar perfiles y etapas",
            height=38,
            corner_radius=9,
            fg_color="#493326",
            hover_color="#60432E",
            font=ctk.CTkFont(size=12, weight="bold"),
            command=lambda: self.tabs.set("Perfiles y etapas")
        ).pack(fill="x", pady=(0, 9))

        self.btn_iniciar = ctk.CTkButton(
            botones,
            text="▶  INICIAR CARGA",
            height=49,
            corner_radius=11,
            fg_color="#269B3D",
            hover_color="#1D7D31",
            font=ctk.CTkFont(size=15, weight="bold"),
            command=self._iniciar_seleccion
        )

        self.btn_iniciar.pack(fill="x")

        self._actualizar_opciones_seleccion()

    # ========================================================
    # CAMBIAR MODO DE SELECCION
    # ========================================================

    def _cambiar_modo(self, modo):
        self.modo_seleccion = modo

        if modo == "Etapas del proceso":
            self.lbl_titulo_seleccion.configure(
                text="3. Selecciona las etapas"
            )
            self.lbl_enfriamiento.configure(
                text="Las etapas seleccionadas se ejecutan seguidas, sin enfriamiento."
            )
        else:
            self.lbl_titulo_seleccion.configure(
                text="3. Selecciona el nivel de tueste"
            )
            self.lbl_enfriamiento.configure(
                text="Se aplica entre los perfiles seleccionados y al finalizar."
            )

        self._actualizar_opciones_seleccion()

    def _actualizar_opciones_seleccion(self):
        for widget in self.contenedor_opciones.winfo_children():
            widget.destroy()

        self.profile_vars.clear()

        if self.modo_seleccion == "Etapas del proceso":
            self.lbl_descripcion_modo.configure(
                text=(
                    "Proceso 1: selecciona Secado, Desarrollo de color "
                    "o Desarrollo final. Puedes elegir una o varias etapas."
                )
            )

            opciones = [
                ("1", "Secado", "#C18B45", "Eliminación de humedad"),
                ("2", "Desarrollo de color", "#B4773D", "Cambio de color y aroma"),
                ("3", "Desarrollo final", "#8B542B", "Desarrollo del tueste")
            ]

            seleccion = self.etapas_seleccionadas

        else:
            self.lbl_descripcion_modo.configure(
                text=(
                    "Proceso 2: selecciona el nivel de tueste. "
                    "Cada perfil contiene sus tres etapas y tiempos."
                )
            )

            opciones = [
                ("1", "Tueste claro", "#6B9B55", "Desarrollo ligero"),
                ("2", "Tueste medio", "#B4773D", "Balance de sabor"),
                ("3", "Tueste oscuro", "#68412D", "Mayor desarrollo")
            ]

            seleccion = self.seleccionados

        self.contenedor_opciones.grid_columnconfigure(0, weight=1)

        for fila, (pid, nombre, color, descripcion) in enumerate(opciones):
            if self.modo_seleccion == "Etapas del proceso":
                etapa = self.etapas_proceso[pid][0]
                duracion = self._formatear_tiempo(
                    etapa["seconds"]
                )
            else:
                etapas = self.perfiles.get(pid, {}).get("stages", [])
                total = sum(
                    int(e.get("seconds", 0))
                    for e in etapas
                )
                duracion = self._formatear_tiempo(total)

            card = ctk.CTkFrame(
                self.contenedor_opciones,
                fg_color=PANEL_ALT,
                corner_radius=11,
                border_width=1,
                border_color=color
            )

            card.grid(
                row=fila,
                column=0,
                sticky="ew",
                padx=3,
                pady=5
            )

            card.grid_columnconfigure(0, weight=1)

            ctk.CTkLabel(
                card,
                text=nombre,
                text_color=TEXT,
                font=ctk.CTkFont(size=13, weight="bold")
            ).grid(
                row=0,
                column=0,
                sticky="w",
                padx=12,
                pady=(9, 0)
            )

            ctk.CTkLabel(
                card,
                text=descripcion,
                text_color=MUTED,
                font=ctk.CTkFont(size=10)
            ).grid(
                row=1,
                column=0,
                sticky="w",
                padx=12,
                pady=(0, 8)
            )

            ctk.CTkLabel(
                card,
                text=duracion,
                text_color="#F1C18B",
                font=ctk.CTkFont(size=14, weight="bold")
            ).grid(
                row=0,
                column=1,
                sticky="e",
                padx=12,
                pady=(8, 0)
            )

            var = tk.BooleanVar(value=pid in seleccion)
            self.profile_vars[pid] = var

            ctk.CTkCheckBox(
                card,
                text="Seleccionar",
                variable=var,
                checkbox_width=19,
                checkbox_height=19,
                font=ctk.CTkFont(size=11),
                fg_color=GREEN,
                hover_color="#25863B",
                command=lambda x=pid, v=var: self._cambiar_seleccion(x, v)
            ).grid(
                row=1,
                column=1,
                sticky="e",
                padx=10,
                pady=(0, 8)
            )

    def _cambiar_seleccion(self, pid, variable):
        if self.modo_seleccion == "Etapas del proceso":
            if variable.get():
                self.etapas_seleccionadas.add(pid)
            else:
                self.etapas_seleccionadas.discard(pid)
        else:
            if variable.get():
                self.seleccionados.add(pid)
            else:
                self.seleccionados.discard(pid)

    # ========================================================
    # CAMBIAR TIPO DE CAFE
    # ========================================================

    def _seleccionar_tipo_cafe(self, tipo):
        if tipo not in TIPOS_CAFE:
            return

        tipo_anterior = self.perfiles.get("_tipo_cafe", "Arábica")

        confirmar = messagebox.askyesno(
            "Cambiar tipo de café",
            f"¿Deseas cargar los perfiles predeterminados para {tipo}?\n\n"
            "Se reemplazarán los tiempos actuales de claro, medio y oscuro."
        )

        if not confirmar:
            self.tipo_cafe_var.set(tipo_anterior)
            return

        perfiles_anteriores = json.loads(json.dumps(self.perfiles))

        try:
            preajustes = obtener_preajustes_cafe(tipo)

            for pid in ("1", "2", "3"):
                self.perfiles[pid]["stages"] = [
                    etapa.copy()
                    for etapa in preajustes[pid]
                ]

            self.perfiles["_tipo_cafe"] = tipo
            self.etapas_proceso = obtener_etapas_proceso(tipo)
            self.perfiles["_etapas_proceso"] = self.etapas_proceso

            guardar_perfiles(self.perfiles)

        except (OSError, KeyError, TypeError) as error:
            self.perfiles = perfiles_anteriores

            self.tipo_cafe_var.set(
                self.perfiles.get("_tipo_cafe", "Arábica")
            )

            messagebox.showerror(
                "Error al guardar",
                str(error)
            )
            return

        self._actualizar_opciones_seleccion()
        self._cargar_editor()

        self._mostrar_estado(
            f"Perfiles predeterminados cargados para {tipo}."
        )

        messagebox.showinfo(
            "Perfiles cargados",
            f"Se cargaron los tiempos predeterminados para {tipo}."
        )

    # ========================================================
    # GRAFICA
    # ========================================================

    def _crear_grafica(self, parent):
        panel = ctk.CTkFrame(
            parent,
            fg_color=PANEL,
            corner_radius=16,
            border_width=1,
            border_color=BORDER
        )

        panel.grid(
            row=0,
            column=0,
            sticky="nsew",
            pady=(5, 9)
        )

        panel.grid_columnconfigure(0, weight=1)
        panel.grid_rowconfigure(1, weight=1)

        head = ctk.CTkFrame(
            panel,
            fg_color="transparent"
        )

        head.grid(
            row=0,
            column=0,
            sticky="ew",
            padx=19,
            pady=(14, 4)
        )

        head.grid_columnconfigure(0, weight=1)

        ctk.CTkLabel(
            head,
            text="MONITOREO DE TEMPERATURA",
            text_color=TEXT,
            font=ctk.CTkFont(size=15, weight="bold")
        ).grid(row=0, column=0, sticky="w")

        self.lbl_muestras = ctk.CTkLabel(
            head,
            text="0 mediciones",
            text_color=MUTED,
            font=ctk.CTkFont(size=11)
        )

        self.lbl_muestras.grid(
            row=0,
            column=1,
            sticky="e"
        )

        self.figura = Figure(figsize=(8, 3.3), dpi=100)
        self.figura.patch.set_facecolor(PANEL)

        self.eje = self.figura.add_subplot(111)
        self.eje.set_facecolor(PANEL)

        self.eje.set_xlabel(
            "Tiempo transcurrido (min)",
            color=MUTED,
            fontsize=10
        )

        self.eje.set_ylabel(
            "Temperatura (°C)",
            color=MUTED,
            fontsize=10
        )

        self.eje.tick_params(colors=MUTED, labelsize=9)

        self.eje.grid(
            True,
            color="#806B59",
            alpha=0.25,
            linestyle="--"
        )

        for spine in self.eje.spines.values():
            spine.set_color(BORDER)

        self.linea_real, = self.eje.plot(
            [],
            [],
            color="#F08A24",
            linewidth=2.8,
            label="Temperatura del grano"
        )

        self.linea_objetivo, = self.eje.plot(
            [],
            [],
            color="#F5E8D8",
            linewidth=1.8,
            linestyle="--",
            label="Temperatura objetivo"
        )

        leyenda = self.eje.legend(
            loc="upper left",
            facecolor=PANEL_ALT,
            edgecolor=BORDER,
            fontsize=9
        )

        for texto in leyenda.get_texts():
            texto.set_color(TEXT)

        self.figura.tight_layout(pad=1.5)

        self.canvas = FigureCanvasTkAgg(
            self.figura,
            master=panel
        )

        self.canvas.get_tk_widget().configure(
            highlightthickness=0,
            background=PANEL
        )

        self.canvas.get_tk_widget().grid(
            row=1,
            column=0,
            sticky="nsew",
            padx=12,
            pady=(0, 10)
        )

    # ========================================================
    # VARIABLES Y CONTROLES
    # ========================================================

    def _crear_panel_inferior(self, parent):
        inferior = ctk.CTkFrame(
            parent,
            fg_color="transparent"
        )

        inferior.grid(
            row=1,
            column=0,
            sticky="nsew",
            pady=(0, 5)
        )

        inferior.grid_columnconfigure(0, weight=5)
        inferior.grid_columnconfigure(1, weight=2)
        inferior.grid_columnconfigure(2, weight=2)

        variables = self._tarjeta(
            inferior,
            "VARIABLES DEL SISTEMA",
            0
        )

        contenedor = ctk.CTkFrame(
            variables,
            fg_color="transparent"
        )

        contenedor.pack(
            fill="both",
            expand=True,
            padx=7,
            pady=(3, 8)
        )

        for columna in range(4):
            contenedor.grid_columnconfigure(columna, weight=1)

        for fila in range(2):
            contenedor.grid_rowconfigure(fila, weight=1)

        items = [
            ("Temperatura del grano", "temp"),
            ("Temperatura objetivo", "target"),
            ("Temperatura ambiente", "ambient"),
            ("Humedad ambiente", "humidity"),
            ("Motor", "motor"),
            ("Resistencia", "heater"),
            ("Ventilador", "fan")
        ]

        self.indicadores = {}

        for idx, (titulo, clave) in enumerate(items):
            fila = idx // 4
            columna = idx % 4

            box = ctk.CTkFrame(
                contenedor,
                fg_color=PANEL_ALT,
                corner_radius=10,
                border_width=1,
                border_color="#493326"
            )

            box.grid(
                row=fila,
                column=columna,
                sticky="nsew",
                padx=3,
                pady=3
            )

            ctk.CTkLabel(
                box,
                text=titulo,
                text_color=MUTED,
                font=ctk.CTkFont(size=10),
                wraplength=125,
                justify="center"
            ).pack(padx=4, pady=(8, 3))

            var = tk.StringVar(value="--")
            self.indicadores[clave] = var

            ctk.CTkLabel(
                box,
                textvariable=var,
                text_color=TEXT,
                font=ctk.CTkFont(size=13, weight="bold")
            ).pack(padx=4, pady=(0, 8))

        estado = self._tarjeta(inferior, "ESTADO", 1)

        self.lbl_estado_proceso = ctk.CTkLabel(
            estado,
            text="Listo para iniciar",
            text_color="#82D879",
            font=ctk.CTkFont(size=13, weight="bold"),
            wraplength=165,
            justify="left"
        )

        self.lbl_estado_proceso.pack(
            anchor="w",
            padx=12,
            pady=(9, 3)
        )

        self.lbl_estado_general = ctk.CTkLabel(
            estado,
            text="Esperando conexión",
            text_color=MUTED,
            font=ctk.CTkFont(size=10),
            wraplength=165,
            justify="left"
        )

        self.lbl_estado_general.pack(
            anchor="w",
            padx=12,
            pady=(0, 9)
        )

        tiempo = self._tarjeta(inferior, "TIEMPO", 2)

        self.lbl_tiempo = ctk.CTkLabel(
            tiempo,
            text="--:--",
            text_color=TEXT,
            font=ctk.CTkFont(size=25, weight="bold")
        )

        self.lbl_tiempo.pack(padx=8, pady=(10, 0))

        ctk.CTkLabel(
            tiempo,
            text="Tiempo restante",
            text_color=MUTED,
            font=ctk.CTkFont(size=10)
        ).pack(padx=8, pady=(0, 3))

        self.lbl_fase_tiempo = ctk.CTkLabel(
            tiempo,
            text="Etapa de tueste",
            text_color="#E6B66C",
            font=ctk.CTkFont(size=10, weight="bold"),
            wraplength=135
        )

        self.lbl_fase_tiempo.pack(padx=8, pady=(0, 8))

        controles = ctk.CTkFrame(
            parent,
            fg_color=PANEL,
            corner_radius=12,
            border_width=1,
            border_color=BORDER
        )

        controles.grid(
            row=2,
            column=0,
            sticky="ew",
            pady=(5, 2)
        )

        fila = ctk.CTkFrame(
            controles,
            fg_color="transparent"
        )

        fila.pack(fill="x", padx=10, pady=7)

        acciones = [
            (
                "Ⅱ  PAUSAR",
                "#A76520",
                "#865018",
                lambda: self._enviar_comando("PAUSE")
            ),
            (
                "▶  REANUDAR",
                "#286F9A",
                "#205779",
                lambda: self._enviar_comando("RESUME")
            ),
            (
                "■  DETENER",
                "#A8322B",
                "#842720",
                self._detener_proceso
            )
        ]

        for texto, color, hover, funcion in acciones:
            ctk.CTkButton(
                fila,
                text=texto,
                height=36,
                corner_radius=9,
                fg_color=color,
                hover_color=hover,
                font=ctk.CTkFont(size=12, weight="bold"),
                command=funcion
            ).pack(
                side="left",
                expand=True,
                fill="x",
                padx=5
            )

    def _tarjeta(self, parent, titulo, columna):
        panel = ctk.CTkFrame(
            parent,
            fg_color=PANEL,
            corner_radius=14,
            border_width=1,
            border_color=BORDER
        )

        panel.grid(
            row=0,
            column=columna,
            sticky="nsew",
            padx=4
        )

        ctk.CTkLabel(
            panel,
            text=titulo,
            text_color=TEXT,
            font=ctk.CTkFont(size=11, weight="bold")
        ).pack(
            anchor="w",
            padx=12,
            pady=(9, 2)
        )

        return panel

    # ========================================================
    # EDITOR DE PERFILES Y ETAPAS
    # ========================================================

    def _crear_editor(self, parent):
        parent.grid_columnconfigure(0, weight=1)
        parent.grid_rowconfigure(2, weight=1)

        ctk.CTkLabel(
            parent,
            text="Configuración de perfiles de café",
            text_color=TEXT,
            font=ctk.CTkFont(size=23, weight="bold")
        ).grid(
            row=0,
            column=0,
            sticky="w",
            padx=12,
            pady=(12, 2)
        )

        ctk.CTkLabel(
            parent,
            text=(
                "Selecciona una etapa o nivel de tueste para editar "
                "sus variables. Las temperaturas son referencias locales; "
                "el firmware actual controla las etapas por tiempo."
            ),
            text_color="#E6B66C",
            wraplength=1100,
            justify="left",
            font=ctk.CTkFont(size=11)
        ).grid(
            row=1,
            column=0,
            sticky="w",
            padx=12,
            pady=(0, 8)
        )

        cuerpo = ctk.CTkFrame(
            parent,
            fg_color="transparent"
        )

        cuerpo.grid(
            row=2,
            column=0,
            sticky="nsew",
            padx=8,
            pady=5
        )

        cuerpo.grid_columnconfigure(0, weight=0, minsize=280)
        cuerpo.grid_columnconfigure(1, weight=1)
        cuerpo.grid_rowconfigure(0, weight=1)

        # Panel izquierdo: seis opciones.
        panel_opciones = ctk.CTkFrame(
            cuerpo,
            fg_color=PANEL,
            corner_radius=14
        )

        panel_opciones.grid(
            row=0,
            column=0,
            sticky="nsew",
            padx=(0, 10)
        )

        ctk.CTkLabel(
            panel_opciones,
            text="ETAPAS Y TUESTES",
            text_color=TEXT,
            font=ctk.CTkFont(size=16, weight="bold")
        ).pack(
            anchor="w",
            padx=15,
            pady=(17, 10)
        )

        self.botones_editor = {}

        opciones_editor = [
            ("proceso", "1", "Secado", "#A8783C"),
            ("proceso", "2", "Desarrollo de color", "#B4773D"),
            ("proceso", "3", "Desarrollo final", "#8B542B"),
            ("tueste", "1", "Tueste claro", "#6B9B55"),
            ("tueste", "2", "Tueste medio", "#B4773D"),
            ("tueste", "3", "Tueste oscuro", "#68412D")
        ]

        for categoria, identificador, nombre, color in opciones_editor:
            clave = (categoria, identificador)

            boton = ctk.CTkButton(
                panel_opciones,
                text=nombre,
                height=49,
                corner_radius=9,
                fg_color=PANEL_ALT,
                hover_color=color,
                text_color=TEXT,
                anchor="w",
                font=ctk.CTkFont(size=13, weight="bold"),
                command=lambda c=categoria, i=identificador:
                    self._seleccionar_item_editor(c, i)
            )

            boton.pack(
                fill="x",
                padx=12,
                pady=5
            )

            self.botones_editor[clave] = boton

        ctk.CTkLabel(
            panel_opciones,
            text="Selecciona cualquiera de los seis elementos para modificar sus valores.",
            text_color=MUTED,
            wraplength=235,
            justify="left",
            font=ctk.CTkFont(size=11)
        ).pack(
            anchor="w",
            padx=15,
            pady=(14, 10)
        )

        self.lbl_tipo_editor = ctk.CTkLabel(
            panel_opciones,
            text="Tipo de café: " + self.perfiles.get("_tipo_cafe", "Arábica"),
            text_color="#E6B66C",
            font=ctk.CTkFont(size=11, weight="bold"),
            wraplength=235
        )

        self.lbl_tipo_editor.pack(
            anchor="w",
            padx=15,
            pady=(5, 15)
        )

        # Panel derecho: formulario.
        self.panel_editor_derecho = ctk.CTkFrame(
            cuerpo,
            fg_color=PANEL,
            corner_radius=14
        )

        self.panel_editor_derecho.grid(
            row=0,
            column=1,
            sticky="nsew"
        )

        self.panel_editor_derecho.grid_columnconfigure(0, weight=1)
        self.panel_editor_derecho.grid_rowconfigure(1, weight=1)

        self.lbl_editor_titulo = ctk.CTkLabel(
            self.panel_editor_derecho,
            text="Selecciona una etapa",
            text_color=TEXT,
            font=ctk.CTkFont(size=19, weight="bold")
        )

        self.lbl_editor_titulo.grid(
            row=0,
            column=0,
            sticky="w",
            padx=20,
            pady=(17, 5)
        )

        self.editor_scroll = ctk.CTkScrollableFrame(
            self.panel_editor_derecho,
            fg_color="transparent",
            scrollbar_button_color="#8B542B",
            scrollbar_button_hover_color="#A66531"
        )

        self.editor_scroll.grid(
            row=1,
            column=0,
            sticky="nsew",
            padx=10,
            pady=(0, 5)
        )

        self.editor_formulario = ctk.CTkFrame(
            self.editor_scroll,
            fg_color="transparent"
        )

        self.editor_formulario.pack(
            fill="both",
            expand=True,
            padx=8,
            pady=5
        )

        self.editor_nombre_var = tk.StringVar()
        self.editor_stage_vars = []

        self.editor_pie = ctk.CTkFrame(
            self.panel_editor_derecho,
            fg_color="transparent"
        )

        self.editor_pie.grid(
            row=2,
            column=0,
            sticky="ew",
            padx=15,
            pady=(5, 15)
        )

        self.editor_pie.grid_columnconfigure(0, weight=1)

        self.lbl_total_editor = ctk.CTkLabel(
            self.editor_pie,
            text="Duración total: 00:00",
            text_color="#F1C18B",
            font=ctk.CTkFont(size=14, weight="bold")
        )

        self.lbl_total_editor.grid(
            row=0,
            column=0,
            sticky="w",
            pady=(0, 8)
        )

        self.btn_guardar_editor = ctk.CTkButton(
            self.editor_pie,
            text="GUARDAR CAMBIOS",
            height=44,
            corner_radius=9,
            fg_color="#278B40",
            hover_color="#1E7133",
            font=ctk.CTkFont(size=13, weight="bold"),
            command=self._guardar_perfil_editor
        )

        self.btn_guardar_editor.grid(
            row=1,
            column=0,
            sticky="ew"
        )

        self._seleccionar_item_editor("proceso", "1")

    # ========================================================
    # SELECCIONAR ELEMENTO DEL EDITOR
    # ========================================================

    def _seleccionar_item_editor(self, categoria, identificador):
        self.editor_categoria = categoria
        self.editor_id = identificador

        for (cat, pid), boton in self.botones_editor.items():
            if cat == categoria and pid == identificador:
                boton.configure(
                    fg_color="#8B542B",
                    border_width=2,
                    border_color="#E6B66C"
                )
            else:
                boton.configure(
                    fg_color=PANEL_ALT,
                    border_width=0
                )

        self._cargar_editor()

    # ========================================================
    # LIMPIAR FORMULARIO DEL EDITOR
    # ========================================================

    def _limpiar_editor(self):
        for widget in self.editor_formulario.winfo_children():
            widget.destroy()

        self.editor_stage_vars = []

    # ========================================================
    # CREAR CAMPO DEL EDITOR
    # ========================================================

    def _crear_campo_editor(self, parent, titulo, variable, fila):
        ctk.CTkLabel(
            parent,
            text=titulo,
            text_color=MUTED,
            font=ctk.CTkFont(size=12, weight="bold")
        ).grid(
            row=fila,
            column=0,
            sticky="w",
            padx=10,
            pady=(8, 3)
        )

        entrada = ctk.CTkEntry(
            parent,
            textvariable=variable,
            height=39,
            font=ctk.CTkFont(size=13)
        )

        entrada.grid(
            row=fila + 1,
            column=0,
            sticky="ew",
            padx=10,
            pady=(0, 8)
        )

        return entrada

    # ========================================================
    # CARGAR ELEMENTO DEL EDITOR
    # ========================================================

    def _cargar_editor(self):
        if not hasattr(self, "editor_formulario"):
            return

        self._limpiar_editor()

        categoria = self.editor_categoria
        identificador = self.editor_id

        if categoria == "proceso":
            nombre = NOMBRES_ETAPAS[identificador]
            etapas = self.etapas_proceso.get(identificador, [])

            self.lbl_editor_titulo.configure(
                text=nombre
            )

            self.editor_nombre_var = tk.StringVar(
                value=nombre
            )

            self._crear_campo_editor(
                self.editor_formulario,
                "Nombre de la etapa",
                self.editor_nombre_var,
                0
            )

            if not etapas:
                etapas = [{
                    "name": nombre,
                    "temperature": 150,
                    "seconds": 180
                }]

            etapa = etapas[0]

            self._crear_bloque_etapa_editor(
                etapa,
                2,
                "Variables de la etapa"
            )

        else:
            perfil = self.perfiles.get(
                identificador,
                {"name": NOMBRES_TUESTE[identificador], "stages": []}
            )

            nombre = perfil.get(
                "name",
                NOMBRES_TUESTE[identificador]
            )

            self.lbl_editor_titulo.configure(
                text=nombre
            )

            self.editor_nombre_var = tk.StringVar(
                value=nombre
            )

            self._crear_campo_editor(
                self.editor_formulario,
                "Nombre del perfil",
                self.editor_nombre_var,
                0
            )

            etapas = perfil.get("stages", [])

            nombres_base = [
                "Secado",
                "Desarrollo de color",
                "Desarrollo final"
            ]

            temperaturas_base = [150, 175, 185]
            tiempos_base = [180, 150, 170]

            while len(etapas) < 3:
                i = len(etapas)
                etapas.append({
                    "name": nombres_base[i],
                    "temperature": temperaturas_base[i],
                    "seconds": tiempos_base[i]
                })

            for i, etapa in enumerate(etapas[:3]):
                self._crear_bloque_etapa_editor(
                    etapa,
                    2 + i * 7,
                    f"Etapa {i + 1}: {nombres_base[i]}"
                )

        self._actualizar_total_editor()

    # ========================================================
    # BLOQUE DE VARIABLES DE ETAPA
    # ========================================================

    def _crear_bloque_etapa_editor(self, etapa, fila, titulo):
        bloque = ctk.CTkFrame(
            self.editor_formulario,
            fg_color=PANEL_ALT,
            corner_radius=11,
            border_width=1,
            border_color=BORDER
        )

        bloque.grid(
            row=fila,
            column=0,
            sticky="ew",
            padx=8,
            pady=8
        )

        bloque.grid_columnconfigure(0, weight=1)

        ctk.CTkLabel(
            bloque,
            text=titulo,
            text_color="#E6B66C",
            font=ctk.CTkFont(size=14, weight="bold")
        ).grid(
            row=0,
            column=0,
            sticky="w",
            padx=12,
            pady=(10, 5)
        )

        nombre_var = tk.StringVar(
            value=str(etapa.get("name", titulo))
        )

        temperatura = etapa.get("temperature", 150)

        temperatura_var = tk.StringVar(
            value="" if temperatura is None else str(temperatura)
        )

        segundos_var = tk.StringVar(
            value=str(etapa.get("seconds", 180))
        )

        ctk.CTkLabel(
            bloque,
            text="Nombre de la etapa",
            text_color=MUTED,
            font=ctk.CTkFont(size=11, weight="bold")
        ).grid(
            row=1,
            column=0,
            sticky="w",
            padx=12,
            pady=(5, 2)
        )

        ctk.CTkEntry(
            bloque,
            textvariable=nombre_var,
            height=36
        ).grid(
            row=2,
            column=0,
            sticky="ew",
            padx=12,
            pady=(0, 7)
        )

        ctk.CTkLabel(
            bloque,
            text="Temperatura de referencia (°C)",
            text_color=MUTED,
            font=ctk.CTkFont(size=11, weight="bold")
        ).grid(
            row=3,
            column=0,
            sticky="w",
            padx=12,
            pady=(3, 2)
        )

        ctk.CTkEntry(
            bloque,
            textvariable=temperatura_var,
            height=36,
            placeholder_text="Temperatura"
        ).grid(
            row=4,
            column=0,
            sticky="ew",
            padx=12,
            pady=(0, 7)
        )

        ctk.CTkLabel(
            bloque,
            text="Duración (segundos)",
            text_color=MUTED,
            font=ctk.CTkFont(size=11, weight="bold")
        ).grid(
            row=5,
            column=0,
            sticky="w",
            padx=12,
            pady=(3, 2)
        )

        ctk.CTkEntry(
            bloque,
            textvariable=segundos_var,
            height=36,
            placeholder_text="Duración en segundos"
        ).grid(
            row=6,
            column=0,
            sticky="ew",
            padx=12,
            pady=(0, 12)
        )

        self.editor_stage_vars.append({
            "name": nombre_var,
            "temperature": temperatura_var,
            "seconds": segundos_var
        })

    # ========================================================
    # ACTUALIZAR TOTAL DEL EDITOR
    # ========================================================

    def _actualizar_total_editor(self):
        total = 0

        for variables in self.editor_stage_vars:
            try:
                total += int(variables["seconds"].get())
            except (ValueError, TypeError):
                pass

        if hasattr(self, "lbl_total_editor"):
            self.lbl_total_editor.configure(
                text=f"Duración total: {self._formatear_tiempo(total)}"
            )

    # ========================================================
    # GUARDAR EDITOR
    # ========================================================

    def _guardar_perfil_editor(self):
        nombre = self.editor_nombre_var.get().strip()

        if not nombre:
            messagebox.showwarning(
                "Nombre incorrecto",
                "Escribe un nombre para el elemento."
            )
            return

        etapas_nuevas = []

        for numero, variables in enumerate(
            self.editor_stage_vars,
            start=1
        ):
            nombre_etapa = variables["name"].get().strip()

            if not nombre_etapa:
                messagebox.showwarning(
                    "Nombre incorrecto",
                    f"Escribe el nombre de la etapa {numero}."
                )
                return

            try:
                segundos = int(
                    variables["seconds"].get().strip()
                )

                if segundos <= 0:
                    raise ValueError

            except ValueError:
                messagebox.showwarning(
                    "Duración incorrecta",
                    f"La duración de la etapa {numero} debe ser "
                    "un número entero mayor que cero."
                )
                return

            texto_temperatura = (
                variables["temperature"].get().strip()
            )

            temperatura = None

            if texto_temperatura:
                try:
                    temperatura = float(texto_temperatura)

                    if temperatura <= 0 or temperatura > 300:
                        raise ValueError

                except ValueError:
                    messagebox.showwarning(
                        "Temperatura incorrecta",
                        f"La temperatura de la etapa {numero} "
                        "debe estar entre 1 y 300 °C."
                    )
                    return

            etapas_nuevas.append({
                "name": nombre_etapa,
                "temperature": temperatura,
                "seconds": segundos
            })

        if not etapas_nuevas:
            messagebox.showwarning(
                "Sin etapas",
                "No hay variables para guardar."
            )
            return

        if self.editor_categoria == "proceso":
            self.etapas_proceso[self.editor_id] = [
                etapas_nuevas[0]
            ]

        else:
            self.perfiles[self.editor_id]["name"] = nombre
            self.perfiles[self.editor_id]["stages"] = etapas_nuevas

        # Guardar las etapas individuales en el mismo archivo.
        self.perfiles["_etapas_proceso"] = self.etapas_proceso

        try:
            guardar_perfiles(self.perfiles)

        except OSError as error:
            messagebox.showerror(
                "No se pudo guardar",
                str(error)
            )
            return

        # Actualizar los tiempos que aparecen en el panel principal.
        self._actualizar_opciones_seleccion()

        self._actualizar_total_editor()

        if self.editor_categoria == "proceso":
            mensaje = (
                f"La etapa '{nombre}' se guardó correctamente."
            )
        else:
            mensaje = (
                f"El perfil '{nombre}' se guardó correctamente."
            )

        self._mostrar_estado(mensaje)

        messagebox.showinfo(
            "Cambios guardados",
            mensaje
        )

    # ========================================================
    # CONSTRUCCION DE COMANDOS
    # ========================================================

    def _construir_comando_perfil(self, pid):
        if self.modo_seleccion == "Etapas del proceso":
            etapas = []

            for etapa_id in ("1", "2", "3"):
                if etapa_id in self.etapas_seleccionadas:
                    etapas.extend(
                        self.etapas_proceso[etapa_id]
                    )

            nombre = "Etapas seleccionadas"
            perfil_id = "1"

        else:
            perfil = self.perfiles.get(pid)

            if not perfil:
                raise ValueError(f"No existe el perfil {pid}.")

            nombre = perfil.get("name", "").strip()
            etapas = perfil.get("stages", [])
            perfil_id = pid

        nombre = nombre.replace("|", "-").replace(";", "-")

        if not nombre or not etapas:
            raise ValueError(
                "El perfil no tiene nombre o etapas configuradas."
            )

        duraciones = []

        for numero, etapa in enumerate(etapas, 1):
            try:
                segundos = int(etapa.get("seconds", 0))
            except (TypeError, ValueError):
                segundos = 0

            if segundos <= 0:
                raise ValueError(
                    f"La etapa {numero} tiene una duración inválida."
                )

            duraciones.append(str(segundos))

        comando = "|".join(
            ["PROFILE", perfil_id, nombre] + duraciones
        )

        if len(comando) > MAX_LINE_LENGTH:
            raise ValueError(
                "El perfil supera el límite de caracteres."
            )

        return comando

    def _construir_comando_secuencia(self, seleccion, cooling_seconds):
        comando = (
            f"SEQUENCE|{int(cooling_seconds)}|"
            + ";".join(seleccion)
        )

        if len(comando) > MAX_LINE_LENGTH:
            raise ValueError(
                "La secuencia supera el límite de caracteres."
            )

        return comando

    # ========================================================
    # INICIAR CARGA
    # ========================================================

    def _iniciar_seleccion(self):
        if not self.conectado:
            messagebox.showwarning(
                "Sin conexión",
                "Conecta primero con la ESP32 Tostador."
            )
            return

        if self.transaccion_secuencia is not None:
            messagebox.showwarning(
                "Operación en curso",
                "Ya se está enviando una secuencia."
            )
            return

        if self.modo_seleccion == "Etapas del proceso":
            seleccion = [
                pid for pid in ("1", "2", "3")
                if pid in self.etapas_seleccionadas
            ]

            if not seleccion:
                messagebox.showwarning(
                    "Etapas",
                    "Selecciona al menos una etapa."
                )
                return

            ids_secuencia = ["1"]
            cooling_seconds = 0

            comandos_perfiles = [
                self._construir_comando_perfil("1")
            ]

            nombres = [
                NOMBRES_ETAPAS[pid]
                for pid in seleccion
            ]

            texto_enfriamiento = (
                "Sin enfriamiento entre etapas."
            )

        else:
            seleccion = [
                pid for pid in ("1", "2", "3")
                if pid in self.seleccionados
            ]

            if not seleccion:
                messagebox.showwarning(
                    "Niveles de tueste",
                    "Selecciona al menos un nivel de tueste."
                )
                return

            try:
                cooling_min = float(
                    self.var_enfriamiento.get().strip()
                )

                if cooling_min <= 0 or cooling_min > 180:
                    raise ValueError(
                        "El enfriamiento debe ser mayor que cero "
                        "y no superar 180 minutos."
                    )

                cooling_seconds = int(round(cooling_min * 60))

            except (ValueError, TypeError) as error:
                messagebox.showwarning(
                    "Enfriamiento",
                    str(error)
                )
                return

            ids_secuencia = seleccion

            comandos_perfiles = [
                self._construir_comando_perfil(pid)
                for pid in seleccion
            ]

            nombres = [
                self.perfiles[pid].get("name", pid)
                for pid in seleccion
            ]

            texto_enfriamiento = (
                self._formatear_tiempo(cooling_seconds)
            )

        try:
            comando_secuencia = self._construir_comando_secuencia(
                ids_secuencia,
                cooling_seconds
            )

        except ValueError as error:
            messagebox.showwarning(
                "Configuración",
                str(error)
            )
            return

        confirmacion = (
            "Se ejecutará la siguiente configuración sobre la misma carga.\n\n"
            f"Tipo de café: {self.perfiles.get('_tipo_cafe', 'Arábica')}\n"
            f"Modo: {self.modo_seleccion}\n"
            f"Selección: {', '.join(nombres)}\n"
            f"Enfriamiento: {texto_enfriamiento}\n\n"
            "¿Deseas enviar la configuración a la Estación?"
        )

        if not messagebox.askyesno(
            "Iniciar carga de café",
            confirmacion
        ):
            return

        self.transaccion_secuencia = {
            "fase": "perfiles",
            "indice": 0,
            "seleccion": ids_secuencia,
            "comandos_perfiles": comandos_perfiles,
            "comando_secuencia": comando_secuencia
        }

        self.btn_iniciar.configure(state="disabled")
        self._enviar_perfil_pendiente()

    def _programar_timeout_secuencia(self):
        self._cancelar_timeout_secuencia()

        self.timeout_secuencia_id = self.root.after(
            self.timeout_secuencia_ms,
            self._timeout_secuencia
        )

    def _cancelar_timeout_secuencia(self):
        if self.timeout_secuencia_id is not None:
            try:
                self.root.after_cancel(
                    self.timeout_secuencia_id
                )
            except Exception:
                pass

            self.timeout_secuencia_id = None

    def _timeout_secuencia(self):
        self.timeout_secuencia_id = None

        if self.transaccion_secuencia is not None:
            fase = self.transaccion_secuencia.get(
                "fase",
                "operación"
            )

            self._cancelar_transaccion(
                f"Tiempo de espera agotado al confirmar {fase}. "
                "Verifica el estado de la Estación."
            )

    def _enviar_perfil_pendiente(self):
        transaccion = self.transaccion_secuencia

        if transaccion is None:
            return

        indice = transaccion["indice"]
        comandos = transaccion["comandos_perfiles"]

        if indice >= len(comandos):
            return

        if not self.comunicacion.enviar(comandos[indice]):
            self._cancelar_transaccion(
                "No se pudo enviar el perfil. Verifica la conexión."
            )
            return

        self._programar_timeout_secuencia()

        self._mostrar_estado(
            f"Guardando perfil {indice + 1} de {len(comandos)}..."
        )

    def _cancelar_transaccion(self, mensaje):
        self._cancelar_timeout_secuencia()
        self.transaccion_secuencia = None

        if hasattr(self, "btn_iniciar"):
            self.btn_iniciar.configure(state="normal")

        self._mostrar_estado(mensaje)

    # ========================================================
    # CONTROLES
    # ========================================================

    def _detener_proceso(self):
        if not self.conectado:
            messagebox.showwarning(
                "Sin conexión",
                "No existe conexión con la ESP32 Tostador."
            )
            return

        if messagebox.askyesno(
            "Detener tostado",
            "¿Estás seguro de detener el proceso?"
        ):
            self._enviar_comando("STOP")

    def _enviar_comando(self, comando):
        if not self.conectado:
            messagebox.showwarning(
                "Sin conexión",
                "No existe conexión con la ESP32 Tostador."
            )
            return

        if not self.comunicacion.enviar(comando):
            self._mostrar_estado("No se pudo enviar el comando.")

    # ========================================================
    # CONEXION Y EVENTOS
    # ========================================================

    def _conectar(self):
        ip = self.entry_ip.get().strip()

        if not ip or ip == "IP_DE_LA_ESP32_TOSTADOR":
            messagebox.showwarning(
                "Conexión",
                "Ingresa la IP real de la ESP32 Tostador."
            )
            return

        self.comunicacion.conectar(ip)

    def _procesar_eventos(self):
        while not self.eventos.empty():
            tipo, contenido = self.eventos.get()

            if tipo == "conexion":
                self._actualizar_conexion(contenido)
                self._registrar_evento(f"Conexión: {contenido}")

            elif tipo == "dato":
                self._procesar_dato(contenido)

            elif tipo == "error":
                self._mostrar_estado(contenido)
                self._registrar_evento(f"ERROR: {contenido}")

        self.root.after(100, self._procesar_eventos)

    def _actualizar_conexion(self, estado):
        if (
            estado != "Conectado"
            and self.transaccion_secuencia is not None
        ):
            self._cancelar_transaccion(
                "Se perdió la conexión durante la configuración. "
                "Verifica la Estación antes de volver a intentarlo."
            )

        if estado == "Conectado":
            self.conectado = True

            self.lbl_conexion.configure(
                text="● CONECTADO",
                text_color=GREEN
            )

            self.lbl_estado_general.configure(
                text="Comunicación activa con ESP32 Tostador",
                text_color=GREEN
            )

            self._mostrar_estado(
                "Conexión establecida. Consultando estado de la Estación."
            )

        elif estado == "Conectando":
            self.conectado = False

            self.lbl_conexion.configure(
                text="● CONECTANDO",
                text_color="#E6B66C"
            )

            self.lbl_estado_general.configure(
                text="Conectando con el tostador...",
                text_color="#E6B66C"
            )

        else:
            self.conectado = False

            self.lbl_conexion.configure(
                text="● SIN CONEXIÓN",
                text_color=RED
            )

            self.lbl_estado_general.configure(
                text="Comunicación perdida; intentando reconectar",
                text_color=RED
            )

            self._mostrar_estado(
                "Conexión perdida. El control local de la Estación "
                "no depende de la PC."
            )

    # ========================================================
    # RESPUESTAS
    # ========================================================

    def _procesar_dato(self, linea):
        if linea.startswith("HELLO|"):
            self._mostrar_estado(
                "Puente de comunicación identificado."
            )
            return

        if linea.startswith("ACK:"):
            self._procesar_ack(linea)
            return

        if linea.startswith("NACK:"):
            if self.transaccion_secuencia is not None:
                self._cancelar_transaccion(
                    "La Estación rechazó la configuración: " + linea
                )
            else:
                self._mostrar_estado(
                    "La Estación rechazó la operación: " + linea
                )
            return

        if linea.startswith("EVENT|"):
            self._mostrar_estado(
                linea.split("|", 1)[1]
            )
            return

        self._actualizar_datos(linea)

    def _procesar_ack(self, linea):
        transaccion = self.transaccion_secuencia

        if transaccion is None:
            self._mostrar_estado(
                "Confirmación recibida: " + linea
            )
            return

        fase = transaccion.get("fase")

        if linea.startswith("ACK:PROFILE_STORED"):
            if fase != "perfiles":
                return

            self._cancelar_timeout_secuencia()
            transaccion["indice"] += 1

            if transaccion["indice"] < len(
                transaccion["comandos_perfiles"]
            ):
                self._enviar_perfil_pendiente()
                return

            transaccion["fase"] = "secuencia"
            comando = transaccion["comando_secuencia"]

            if not self.comunicacion.enviar(comando):
                self._cancelar_transaccion(
                    "Los perfiles se guardaron, pero no se pudo "
                    "enviar la secuencia."
                )
                return

            self._programar_timeout_secuencia()

            self._mostrar_estado(
                "Perfil guardado. Esperando confirmación de secuencia..."
            )
            return

        if linea.startswith("ACK:SEQUENCE_STORED"):
            if fase != "secuencia":
                return

            self._cancelar_timeout_secuencia()

            if not self.comunicacion.enviar("START_SEQUENCE"):
                self._cancelar_transaccion(
                    "La secuencia quedó guardada, pero no se pudo iniciar."
                )
                return

            self.transaccion_secuencia = None
            self.btn_iniciar.configure(state="normal")

            self._mostrar_estado(
                "Comando de inicio enviado. La Estación continuará "
                "controlando el proceso de forma autónoma."
            )
            return

        self._mostrar_estado(
            "Confirmación recibida: " + linea
        )

    # ========================================================
    # TELEMETRIA
    # ========================================================

    def _actualizar_datos(self, linea):
        if linea.startswith("SYNC|"):
            linea = linea.split("|", 1)[1]

        datos = {}

        for parte in linea.split(";"):
            if "=" in parte:
                clave, valor = parte.split("=", 1)
                datos[clave.strip().upper()] = valor.strip()

        if not datos:
            return

        temp = self._numero(datos.get("TEMP"))
        objetivo = self._numero(datos.get("TARGET"))

        if temp is not None:
            self.datos["temp"] = temp
            self.indicadores["temp"].set(f"{temp:.1f} °C")

        if objetivo is not None:
            self.datos["target"] = objetivo
            self.indicadores["target"].set(f"{objetivo:.1f} °C")

        ambiente = self._numero(datos.get("AMBIENT_TEMP"))

        if ambiente is not None:
            self.datos["ambient"] = ambiente
            self.indicadores["ambient"].set(f"{ambiente:.1f} °C")

        humedad = self._numero(datos.get("HUMIDITY"))

        if humedad is not None:
            self.datos["humidity"] = humedad
            self.indicadores["humidity"].set(f"{humedad:.1f} %")

        dht_valid = datos.get("DHT_VALID", "1").upper()

        if dht_valid in ("0", "FALSE"):
            self.indicadores["ambient"].set("Sin lectura")
            self.indicadores["humidity"].set("Sin lectura")

        restante = datos.get("REMAINING")
        enfriamiento_restante = datos.get("COOLING_REMAINING")

        if enfriamiento_restante is not None:
            self.lbl_tiempo.configure(
                text=self._formatear_tiempo(enfriamiento_restante)
            )

        elif restante is not None:
            self.lbl_tiempo.configure(
                text=self._formatear_tiempo(restante)
            )

        estado = datos.get("STATE")

        if estado:
            estado = estado.upper()

            if "COOL" in estado:
                fase = "Enfriamiento"
            elif "PAUS" in estado:
                fase = "Pausado"
            elif "FINISH" in estado:
                fase = "Carga terminada"
            else:
                fase = "Etapa de tueste"

            self.lbl_fase_tiempo.configure(text=fase)

            self._mostrar_estado(
                f"Estado del proceso: {estado}"
            )

        for clave in ("HEATER", "MOTOR", "FAN"):
            if clave in datos:
                self.indicadores[clave.lower()].set(
                    self._formatear_actuador(datos[clave])
                )

        if "ERROR" in datos and datos["ERROR"]:
            self._mostrar_estado(
                "FALLA REPORTADA: " + datos["ERROR"]
            )

        if temp is not None:
            self._actualizar_grafica(temp, objetivo)

    # ========================================================
    # GRAFICA EN TIEMPO REAL
    # ========================================================

    def _actualizar_grafica(self, temperatura, objetivo):
        tiempo = (
            time.time() - self.inicio_grafica
        ) / 60.0

        self.tiempos.append(tiempo)
        self.temperaturas.append(temperatura)

        if objetivo is None:
            objetivo = (
                self.objetivos[-1]
                if self.objetivos
                else float("nan")
            )

        self.objetivos.append(objetivo)

        self.linea_real.set_data(
            list(self.tiempos),
            list(self.temperaturas)
        )

        self.linea_objetivo.set_data(
            list(self.tiempos),
            list(self.objetivos)
        )

        self.eje.relim()
        self.eje.autoscale_view()
        self.canvas.draw_idle()

        self.lbl_muestras.configure(
            text=f"{len(self.tiempos)} mediciones"
        )

    # ========================================================
    # UTILIDADES
    # ========================================================

    @staticmethod
    def _numero(valor):
        try:
            if valor is None:
                return None

            numero = float(valor)

            if numero != numero:
                return None

            return numero

        except (ValueError, TypeError):
            return None

    @staticmethod
    def _formatear_tiempo(valor):
        try:
            segundos = max(0, int(float(valor)))

            horas = segundos // 3600
            minutos = (segundos % 3600) // 60
            segundos = segundos % 60

            if horas:
                return (
                    f"{horas:02}:"
                    f"{minutos:02}:"
                    f"{segundos:02}"
                )

            return f"{minutos:02}:{segundos:02}"

        except (ValueError, TypeError):
            return "--:--"

    @staticmethod
    def _formatear_actuador(valor):
        valor = valor.strip().upper()

        if valor in (
            "1", "ON", "TRUE", "ENCENDIDO", "ACTIVO"
        ):
            return "ENCENDIDO"

        if valor in (
            "0", "OFF", "FALSE", "APAGADO", "INACTIVO"
        ):
            return "APAGADO"

        return valor if valor else "--"

    def _mostrar_estado(self, mensaje):
        self.lbl_estado_proceso.configure(text=mensaje)

    def _cerrar(self):
        self._cancelar_timeout_secuencia()
        self.transaccion_secuencia = None
        self.comunicacion.desconectar()
        self.root.destroy()

