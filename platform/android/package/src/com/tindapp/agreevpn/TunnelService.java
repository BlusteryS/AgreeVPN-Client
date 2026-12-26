package com.tindapp.agreevpn;

import android.app.*;
import android.content.Intent;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.net.VpnService;
import android.os.ParcelFileDescriptor;

public final class TunnelService extends VpnService {
    static native void report(int session, int fd);
    static volatile int wanted;
    private int session;

    public static void stop(Context context, int token) {
        new Handler(Looper.getMainLooper()).post(() -> {
            if (wanted != token) return;
            wanted = 0;
            context.stopService(new Intent(context, TunnelService.class));
        });
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        int token = intent == null ? 0 : intent.getIntExtra("session", 0);
        if (token == 0 || token != wanted) {
            stopSelf(startId);
            return START_NOT_STICKY;
        }
        session = token;
        try {
            NotificationManager notifications = getSystemService(NotificationManager.class);
            notifications.createNotificationChannel(
                new NotificationChannel("connection", "VPN", NotificationManager.IMPORTANCE_LOW));
            PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                                                           PendingIntent.FLAG_IMMUTABLE);
            startForeground(1, new Notification.Builder(this, "connection")
                                   .setContentTitle("AgreeVPN")
                                   .setSmallIcon(getApplicationInfo().icon)
                                   .setContentIntent(open)
                                   .setOngoing(true)
                                   .build());
            try (ParcelFileDescriptor tunnel = openTunnel()) {
                if (tunnel == null)
                    throw new SecurityException();
                report(session, tunnel.detachFd());
            }
        } catch (SecurityException denied) {
            report(session, -1);
            stopSelf(startId);
        } catch (Exception failure) {
            report(session, -2);
            stopSelf(startId);
        }
        return START_NOT_STICKY;
    }

    private ParcelFileDescriptor openTunnel() throws Exception {
        try {
            return configureTunnel(true);
        } catch (IllegalArgumentException | IllegalStateException unsupported) {
            // A fresh Builder with no IPv6 routes, addresses or DNS blocks that family.
            return configureTunnel(false);
        }
    }

    private ParcelFileDescriptor configureTunnel(boolean ipv6) throws Exception {
        Builder builder = new Builder()
                .setSession("AgreeVPN")
                .setMtu(1400)
                .addAddress("172.31.253.1", 30)
                .addRoute("0.0.0.0", 0)
                .addDnsServer("1.1.1.1")
                .addDnsServer("8.8.8.8");
        if (ipv6)
            builder.addAddress("fd69:6167:7265::1", 126).addRoute("::", 0);
        // Outbound sockets in the child process share the app's UID.
        builder.addDisallowedApplication(getPackageName());
        if (android.os.Build.VERSION.SDK_INT >= 29)
            builder.setMetered(false);
        return builder.establish();
    }

    @Override
    public void onRevoke() {
        report(session, -1);
        stopSelf();
    }
}
