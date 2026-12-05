// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.kernel;

import android.net.http.X509TrustManagerExtensions;
import java.io.ByteArrayInputStream;
import java.security.KeyStore;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;

/**
 * Bridges Android's Network Security Config (system + configured user/enterprise CAs)
 * into native OpenSSL connections via {@code COHAVORA_TLS_TRUST_HOST_CALLBACK}.
 */
public final class AndroidTlsTrustBridge implements CohavoraKernelBridge.TlsVerifier {
    private final X509TrustManagerExtensions trustManagerExtensions;

    public AndroidTlsTrustBridge() throws Exception {
        TrustManagerFactory factory = TrustManagerFactory.getInstance(
            TrustManagerFactory.getDefaultAlgorithm());
        factory.init((KeyStore) null);
        X509TrustManager chosen = null;
        for (TrustManager manager : factory.getTrustManagers()) {
            if (manager instanceof X509TrustManager) {
                chosen = (X509TrustManager) manager;
                break;
            }
        }
        if (chosen == null) {
            throw new IllegalStateException("No default X509TrustManager available");
        }
        this.trustManagerExtensions = new X509TrustManagerExtensions(chosen);
    }

    @Override
    public boolean verifyServerChain(String hostname, byte[][] certChainDer) {
        if (hostname == null || hostname.isEmpty() || certChainDer == null || certChainDer.length == 0) {
            return false;
        }
        try {
            CertificateFactory cf = CertificateFactory.getInstance("X.509");
            X509Certificate[] chain = new X509Certificate[certChainDer.length];
            for (int i = 0; i < certChainDer.length; ++i) {
                chain[i] = (X509Certificate) cf.generateCertificate(
                    new ByteArrayInputStream(certChainDer[i]));
            }
            String keyAlg = (chain[0] != null && chain[0].getPublicKey() != null)
                ? chain[0].getPublicKey().getAlgorithm()
                : "";
            String authType;
            if ("EC".equalsIgnoreCase(keyAlg) || "ECDSA".equalsIgnoreCase(keyAlg)) {
                authType = "ECDHE_ECDSA";
            } else if ("RSA".equalsIgnoreCase(keyAlg)) {
                authType = "ECDHE_RSA";
            } else if ("DSA".equalsIgnoreCase(keyAlg)) {
                authType = "DHE_DSS";
            } else {
                authType = "GENERIC";
            }
            trustManagerExtensions.checkServerTrusted(chain, authType, hostname);
            return true;
        } catch (Exception ex) {
            return false;
        }
    }
}
