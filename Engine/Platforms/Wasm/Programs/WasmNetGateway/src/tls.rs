// SPDX-License-Identifier: MIT OR Apache-2.0
// TLS certificate loader and ephemeral dev certificate generator (WebTransport requires <= 14-day ECDSA certs for serverCertificateHashes).

use base64::Engine;
use rcgen::{CertificateParams, KeyPair, PKCS_ECDSA_P256_SHA256};
use rustls::pki_types::{CertificateDer, PrivateKeyDer};
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::BufReader;
use std::path::Path;
use std::time::{Duration, SystemTime};

#[derive(Debug, Clone)]
pub struct LoadedTlsMaterial {
    pub cert_pem: String,
    pub key_pem: String,
    pub cert_der: Vec<Vec<u8>>,
    pub key_der: Vec<u8>,
    pub sha256_base64: String,
    pub sha256_hex: String,
}

impl LoadedTlsMaterial {
    pub fn from_pem_files(cert_path: &Path, key_path: &Path) -> Result<Self, String> {
        let cert_pem = std::fs::read_to_string(cert_path)
            .map_err(|e| format!("failed to read TLS cert {}: {e}", cert_path.display()))?;
        let key_pem = std::fs::read_to_string(key_path)
            .map_err(|e| format!("failed to read TLS key {}: {e}", key_path.display()))?;

        let mut cert_reader = BufReader::new(File::open(cert_path).map_err(|e| e.to_string())?);
        let certs: Vec<CertificateDer<'static>> = rustls_pemfile::certs(&mut cert_reader)
            .collect::<Result<Vec<_>, _>>()
            .map_err(|e| format!("invalid cert PEM: {e}"))?;
        if certs.is_empty() {
            return Err("TLS certificate PEM contains no certificates".to_string());
        }

        let mut key_reader = BufReader::new(File::open(key_path).map_err(|e| e.to_string())?);
        let key = rustls_pemfile::private_key(&mut key_reader)
            .map_err(|e| format!("invalid private key PEM: {e}"))?
            .ok_or_else(|| "TLS key PEM contains no private key".to_string())?;

        let (sha256_base64, sha256_hex) = compute_cert_fingerprints(certs[0].as_ref());
        Ok(Self {
            cert_pem,
            key_pem,
            cert_der: certs.into_iter().map(|c| c.as_ref().to_vec()).collect(),
            key_der: key.secret_der().to_vec(),
            sha256_base64,
            sha256_hex,
        })
    }

    /// Generates an ephemeral 10-day ECDSA P-256 self-signed certificate compliant with Chromium/Firefox
    /// WebTransport `serverCertificateHashes` rules (<= 14 days validity, ECDSA key).
    pub fn generate_self_signed_dev(hosts: &[String]) -> Result<Self, String> {
        let mut san_list: Vec<String> = hosts.to_vec();
        if san_list.is_empty() {
            san_list.push("localhost".to_string());
            san_list.push("127.0.0.1".to_string());
        }
        let mut params = CertificateParams::new(san_list).map_err(|e| e.to_string())?;
        let now = SystemTime::now();
        params.not_before = (now - Duration::from_secs(300)).into();
        params.not_after = (now + Duration::from_secs(10 * 24 * 3600)).into();
        let key_pair = KeyPair::generate_for(&PKCS_ECDSA_P256_SHA256).map_err(|e| e.to_string())?;
        let cert = params.self_signed(&key_pair).map_err(|e| e.to_string())?;

        let der = cert.der().as_ref().to_vec();
        let (sha256_base64, sha256_hex) = compute_cert_fingerprints(&der);
        Ok(Self {
            cert_pem: cert.pem(),
            key_pem: key_pair.serialize_pem(),
            cert_der: vec![der],
            key_der: key_pair.serialize_der(),
            sha256_base64,
            sha256_hex,
        })
    }

    pub fn to_rustls_server_config(&self) -> Result<rustls::ServerConfig, String> {
        let certs: Vec<CertificateDer<'static>> = self
            .cert_der
            .iter()
            .cloned()
            .map(CertificateDer::from)
            .collect();
        let key = PrivateKeyDer::try_from(self.key_der.clone())
            .map_err(|e| format!("failed to parse private key DER: {e}"))?;
        let config = rustls::ServerConfig::builder()
            .with_no_client_auth()
            .with_single_cert(certs, key)
            .map_err(|e| format!("failed to build rustls ServerConfig: {e}"))?;
        Ok(config)
    }

    pub fn to_wtransport_identity(&self) -> Result<wtransport::Identity, String> {
        let certs: Vec<wtransport::tls::Certificate> = self
            .cert_der
            .iter()
            .cloned()
            .map(wtransport::tls::Certificate::from_der)
            .collect::<Result<Vec<_>, _>>()
            .map_err(|e| format!("failed to construct wtransport certificate: {e}"))?;
        let key = wtransport::tls::PrivateKey::from_der_pkcs8(self.key_der.clone());
        Ok(wtransport::Identity::new(
            wtransport::tls::CertificateChain::new(certs),
            key,
        ))
    }
}

pub fn compute_cert_fingerprints(der: &[u8]) -> (String, String) {
    let digest = Sha256::digest(der);
    let b64 = base64::engine::general_purpose::STANDARD.encode(digest);
    let hex = digest.iter().map(|b| format!("{b:02x}")).collect::<Vec<_>>().join(":");
    (b64, hex)
}
