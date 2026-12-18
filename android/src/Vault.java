package dev.routerbox.s3;

import android.content.Context;
import android.hardware.biometrics.BiometricPrompt;
import android.os.Build;
import android.os.CancellationSignal;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.*;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;

/** Per-origin Keystore keys require a strong biometric for each cipher operation. */
final class Vault {
    private static final String FILE = "admin";
    private static final String STORE = "AndroidKeyStore";
    private static final String PREFIX = "routerbox.";
    private static final int PIN = 32, IV = 12;
    private static KeyStore keys() throws Exception {
        KeyStore ks = KeyStore.getInstance(STORE);
        ks.load(null);
        return ks;
    }
    static boolean saved(Context ctx, String origin) {
        return Build.VERSION.SDK_INT >= 28 && ctx.getSharedPreferences(FILE,0).contains(origin);
    }
    static void forget(Context ctx, String origin) {
        ctx.getSharedPreferences(FILE,0).edit().remove(origin).apply();
        try { keys().deleteEntry(PREFIX + origin); }
        catch (Exception ignored) { /* The encrypted record has already been removed. */ }
    }

    interface Granted {
        void use(String password, byte[] pin);
    }

    private static SecretKey create(String name) throws Exception {
        KeyGenParameterSpec.Builder spec = new KeyGenParameterSpec.Builder(name,
            KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setUserAuthenticationRequired(true)
            .setInvalidatedByBiometricEnrollment(true);
        if (Build.VERSION.SDK_INT >= 30)
            spec.setUserAuthenticationParameters(0, KeyProperties.AUTH_BIOMETRIC_STRONG);
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,STORE);
        generator.init(spec.build());
        return generator.generateKey();
    }

    /** Pass a password only to enroll it after successful server authentication. */
    static CancellationSignal prompt(Page page, String origin, String password, byte[] server, Granted granted) {
        CancellationSignal signal = new CancellationSignal();
        Runnable failed = () -> page.toast(page.tr("Биометрия недоступна. Введите пароль вручную.",
            "Biometrics unavailable. Enter your password manually."));
        if (Build.VERSION.SDK_INT < 28) { failed.run(); return signal; }
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            String alias = PREFIX + origin;
            byte[] pin = new byte[PIN];
            byte[] input;
            if (password != null) {
                System.arraycopy(server,0,pin,0,PIN);
                cipher.init(Cipher.ENCRYPT_MODE,create(alias));
                input = password.getBytes(StandardCharsets.UTF_8);
            } else {
                String raw = page.getSharedPreferences(FILE,0).getString(origin,"");
                ByteBuffer record = ByteBuffer.wrap(Base64.getDecoder().decode(raw));
                byte[] iv = new byte[IV];
                record.get(pin).get(iv);
                input = new byte[record.remaining()];
                record.get(input);
                cipher.init(Cipher.DECRYPT_MODE,keys().getKey(alias,null),new GCMParameterSpec(128,iv));
            }

            BiometricPrompt prompt = new BiometricPrompt.Builder(page)
                .setTitle(password == null ? page.tr("Войти как администратор","Admin sign-in") :
                    page.tr("Сохранить пароль","Save password"))
                .setSubtitle(origin)
                .setNegativeButton(page.getString(android.R.string.cancel),page.getMainExecutor(),
                    (d,i) -> Arrays.fill(input,(byte)0))
                .build();
            prompt.authenticate(new BiometricPrompt.CryptoObject(cipher),signal,page.getMainExecutor(),
                new BiometricPrompt.AuthenticationCallback() {
                    @Override public void onAuthenticationError(int code, CharSequence message) {
                        Arrays.fill(input,(byte)0);
                        if (!page.isFinishing() && !signal.isCanceled()) failed.run();
                    }
                    @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result) {
                        try {
                            if (page.isFinishing() || page.isDestroyed() || signal.isCanceled()) return;
                            Cipher authorized = result.getCryptoObject().getCipher();
                            authorized.updateAAD(origin.getBytes(StandardCharsets.UTF_8));
                            authorized.updateAAD(pin);
                            byte[] output = authorized.doFinal(input);
                            if (granted != null) {
                                String value = new String(output,StandardCharsets.UTF_8);
                                Arrays.fill(output,(byte)0);
                                granted.use(value,pin);
                            } else {
                                byte[] iv = authorized.getIV();
                                if (iv.length != IV) throw new IllegalStateException();
                                ByteBuffer record = ByteBuffer.allocate(PIN + IV + output.length);
                                record.put(pin).put(iv).put(output);
                                page.getSharedPreferences(FILE,0).edit().putString(origin,
                                    Base64.getEncoder().encodeToString(record.array())).apply();
                                page.toast(page.tr("Пароль сохранён","Password saved"));
                            }
                        } catch (Exception ex) { failed.run(); }
                        finally { Arrays.fill(input,(byte)0); }
                    }
                });
        } catch (Exception ex) { failed.run(); }
        return signal;
    }
}
