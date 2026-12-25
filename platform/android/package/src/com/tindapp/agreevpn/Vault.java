package com.tindapp.agreevpn;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

public final class Vault {
    private static final String ALIAS = "agreevpn.session";
    private static SecretKey key() throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (store.containsAlias(ALIAS))
            return (SecretKey)store.getKey(ALIAS, null);
        KeyGenerator gen = KeyGenerator.getInstance("AES", "AndroidKeyStore");
        gen.init(new KeyGenParameterSpec
                     .Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                     .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                     .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                     .build());
        return gen.generateKey();
    }
    public static String session(Context context, String value) {
        SharedPreferences prefs = context.getSharedPreferences(ALIAS, Context.MODE_PRIVATE);
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            if (value == null) {
                if (!prefs.contains("body"))
                    return "";
                byte[] iv = Base64.decode(prefs.getString("iv", ""), Base64.NO_WRAP);
                cipher.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(128, iv));
                return new String(cipher.doFinal(Base64.decode(prefs.getString("body", ""), Base64.NO_WRAP)),
                                  StandardCharsets.UTF_8);
            }
            if (value.isEmpty())
                prefs.edit().clear().commit();
            else {
                cipher.init(Cipher.ENCRYPT_MODE, key());
                byte[] body = cipher.doFinal(value.getBytes(StandardCharsets.UTF_8));
                prefs.edit()
                    .putString("iv", Base64.encodeToString(cipher.getIV(), Base64.NO_WRAP))
                    .putString("body", Base64.encodeToString(body, Base64.NO_WRAP))
                    .commit();
            }
        } catch (Exception e) {
            prefs.edit().clear().commit();
        }
        return "";
    }
}
