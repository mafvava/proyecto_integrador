from pathlib import Path
import sys
import customtkinter as ctk

from DashboardHMI import DashboardHMI


def main():
    ventana = ctk.CTk()
    DashboardHMI(ventana)
    ventana.mainloop()


if __name__ == "__main__":
    main()
