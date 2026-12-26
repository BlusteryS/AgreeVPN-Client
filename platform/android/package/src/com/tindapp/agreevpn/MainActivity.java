package com.tindapp.agreevpn;

import android.content.Intent;
import android.net.VpnService;
import android.net.Uri;
import android.provider.Settings;
import androidx.core.content.FileProvider;
import java.io.File;
import org.qtproject.qt.android.bindings.QtActivity;

public final class MainActivity extends QtActivity {
    private static final int REQUEST_VPN = 741;
    private int requesting;

    public void installUpdate(String path) {
        runOnUiThread(() -> {
            try {
                if (!getPackageManager().canRequestPackageInstalls()) {
                    startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                             Uri.parse("package:" + getPackageName())));
                    return;
                }
                Uri uri = FileProvider.getUriForFile(this, getPackageName() + ".updates", new File(path));
                startActivity(new Intent(Intent.ACTION_VIEW)
                        .setDataAndType(uri, "application/vnd.android.package-archive")
                        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION));
            } catch (RuntimeException unavailable) {
                // The required update screen stays visible with retry and a release link.
            }
        });
    }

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
