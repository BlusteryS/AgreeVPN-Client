package com.tindapp.agreevpn;

import android.content.Intent;
import android.net.VpnService;
import org.qtproject.qt.android.bindings.QtActivity;

public final class MainActivity extends QtActivity {
    private static final int REQUEST_VPN = 741;
    private int requesting;

    public void requestTunnel(int session) {
        runOnUiThread(() -> {
            TunnelService.wanted = session;
            try {
                Intent consent = VpnService.prepare(this);
                if (consent == null) {
                    launch(session);
                } else if (requesting == 0) {
                    requesting = session;
                    startActivityForResult(consent, REQUEST_VPN);
                } else {
                    TunnelService.report(session, -2);
                }
            } catch (RuntimeException e) {
                requesting = 0;
                TunnelService.report(session, -2);
            }
        });
    }

    private void launch(int session) {
        if (session != 0 && session == TunnelService.wanted) {
            try {
                startForegroundService(new Intent(this, TunnelService.class).putExtra("session", session));
            } catch (RuntimeException e) {
                TunnelService.report(session, -2);
            }
        }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != REQUEST_VPN) return;
        int session = requesting;
        requesting = 0;
        if (result == RESULT_OK) launch(session);
        else TunnelService.report(session, -1);
    }
}
