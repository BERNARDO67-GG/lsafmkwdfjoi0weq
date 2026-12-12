package com.xeque.app;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothServerSocket;
import android.bluetooth.BluetoothSocket;

import java.io.IOException;
import java.util.UUID;

/**
 * Ligação Bluetooth Clássico (RFCOMM) com o protocolo do Stock Heitor.
 * Anfitrião: listenUsingRfcommWithServiceRecord("StockHeitor", UUID) + accept().
 * Convidado: cancelDiscovery() + createRfcommSocketToServiceRecord(UUID) + connect().
 * Todo o I/O roda fora da thread principal; as linhas passam por LineLink.
 */
@SuppressLint("MissingPermission")  // as permissões são pedidas pela MainActivity antes de usar
public final class BtLink {
    public static final UUID SERVICE_UUID = UUID.fromString("7c1a7a52-9d3e-4b1a-9a54-5e7c4f1d0b11");
    public static final String SERVICE_NAME = "StockHeitor";

    public interface Callback {
        void onConnected(String deviceName, LineLink link);
        void onLine(String line);
        void onClosed(String reason);
        void onError(String message);
    }

    private final BluetoothAdapter adapter;
    private final Callback cb;
    private volatile BluetoothServerSocket server;
    private volatile LineLink link;

    public BtLink(BluetoothAdapter adapter, Callback cb) {
        this.adapter = adapter;
        this.cb = cb;
    }

    /** Anfitrião: espera o convidado se conectar. */
    public void host() {
        new Thread(() -> {
            try {
                server = adapter.listenUsingRfcommWithServiceRecord(SERVICE_NAME, SERVICE_UUID);
                BluetoothSocket s = server.accept();
                closeServer();
                start(s);
            } catch (IOException | SecurityException e) {
                if (server != null) cb.onError("não foi possível esperar conexão: " + e.getMessage());
                closeServer();
            }
        }, "xeque-bt-anfitriao").start();
    }

    /** Convidado: conecta no aparelho pareado. */
    public void connect(BluetoothDevice device) {
        new Thread(() -> {
            try {
                try {
                    adapter.cancelDiscovery();
                } catch (SecurityException ignored) {
                    // sem permissão de varredura: não há descoberta em andamento para cancelar
                }
                BluetoothSocket s = device.createRfcommSocketToServiceRecord(SERVICE_UUID);
                s.connect();
                start(s);
            } catch (IOException | SecurityException e) {
                cb.onError("não foi possível conectar: " + e.getMessage());
            }
        }, "xeque-bt-convidado").start();
    }

    private void start(BluetoothSocket s) throws IOException {
        String name = s.getRemoteDevice() != null ? s.getRemoteDevice().getName() : null;
        link = new LineLink(s.getInputStream(), s.getOutputStream(), s, new LineLink.Callback() {
            @Override public void onLine(String line) { cb.onLine(line); }
            @Override public void onClosed(String reason) { cb.onClosed(reason); }
        });
        cb.onConnected(name == null ? "aparelho" : name, link);
    }

    private void closeServer() {
        BluetoothServerSocket sv = server;
        server = null;
        if (sv != null) {
            try {
                sv.close();
            } catch (IOException ignored) {
            }
        }
    }

    public void close() {
        closeServer();
        LineLink l = link;
        link = null;
        if (l != null) l.close();
    }
}
