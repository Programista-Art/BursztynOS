#!/usr/bin/env python3
"""Transport QMP z identyfikacją procesu, terminem i pełnym dziennikiem protokołu."""
import json
import os
import socket
import struct
import time


class Qmp:
    def __init__(self, sciezka, pid, termin, dziennik, gotowosc=30):
        self.termin = termin
        self.dziennik = dziennik
        self.bufor = b''
        self.nr = 0
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            koniec = min(termin, time.monotonic() + gotowosc)
            while True:
                try:
                    self.s.connect(str(sciezka))
                    break
                except (FileNotFoundError, ConnectionRefusedError):
                    if time.monotonic() >= koniec:
                        raise TimeoutError('Brak gniazda QMP')
                    time.sleep(0.05)
            peer, uid, gid = struct.unpack('3i', self.s.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
            self.peer = {'pid': peer, 'uid': uid, 'gid': gid}
            if peer != pid or uid != os.getuid():
                raise ValueError('Gniazdo QMP należy do obcego procesu')
            if 'QMP' not in self.czytaj():
                raise ValueError('Brak powitania QMP')
            if 'return' not in self.polecenie('qmp_capabilities'):
                raise ValueError('Odmowa negocjacji QMP')
        except BaseException:
            self.s.close()
            raise

    def zapisz(self, kierunek, dane):
        self.dziennik.write(json.dumps({'kierunek': kierunek, 'dane': dane}, ensure_ascii=False) + '\n')
        self.dziennik.flush()

    def limit(self):
        pozostalo = self.termin - time.monotonic()
        if pozostalo <= 0:
            raise TimeoutError('Przekroczono budżet QMP')
        self.s.settimeout(min(10, pozostalo))

    def czytaj(self):
        while b'\n' not in self.bufor:
            self.limit()
            b = self.s.recv(65536)
            if not b:
                raise EOFError('Zamknięto QMP')
            self.bufor += b
            if len(self.bufor) > 16 * 1024 * 1024:
                raise ValueError('Zbyt długa wiadomość QMP')
        linia, self.bufor = self.bufor.split(b'\n', 1)
        w = json.loads(linia)
        self.zapisz('odbior', w)
        return w

    def polecenie(self, nazwa, **argumenty):
        self.nr += 1
        w = {'execute': nazwa, 'arguments': argumenty, 'id': self.nr}
        self.limit()
        self.zapisz('wyslanie', w)
        self.s.sendall(json.dumps(w).encode() + b'\n')
        while True:
            odp = self.czytaj()
            if 'event' in odp:
                continue
            if odp.get('id') != self.nr or ('return' in odp) == ('error' in odp):
                raise ValueError('Niespójna odpowiedź QMP')
            return odp

    def close(self):
        self.s.close()
