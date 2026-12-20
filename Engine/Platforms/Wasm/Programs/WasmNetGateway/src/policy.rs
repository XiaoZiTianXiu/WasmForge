// SPDX-License-Identifier: MIT OR Apache-2.0
// Clean-room configuration, CIDR allowlist, Origin & token security guards for WasmNetGateway.

use ipnet::IpNet;
use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use url::Url;

#[derive(Debug, Clone)]
pub struct GatewayPolicy {
    pub allowed_cidrs: Vec<IpNet>,
    pub allowed_ports: Vec<u16>,
    pub allowed_origins: Vec<String>,
    pub auth_token: Option<String>,
    pub max_sessions: usize,
    pub idle_timeout_secs: u64,
    pub max_datagram_bytes: usize,
    pub allow_beacon: bool,
    pub beacon_ports: Vec<u16>,
    pub allow_trace: bool,
    pub insights_upstream: SocketAddr,
}

impl Default for GatewayPolicy {
    fn default() -> Self {
        Self {
            allowed_cidrs: vec![
                "127.0.0.0/8".parse().unwrap(),
                "10.0.0.0/8".parse().unwrap(),
                "172.16.0.0/12".parse().unwrap(),
                "192.168.0.0/16".parse().unwrap(),
                "100.64.0.0/10".parse().unwrap(),
            ],
            allowed_ports: Vec::new(),
            allowed_origins: Vec::new(),
            auth_token: None,
            max_sessions: 256,
            idle_timeout_secs: 300,
            max_datagram_bytes: 1500,
            allow_beacon: false,
            beacon_ports: vec![14001],
            allow_trace: false,
            insights_upstream: SocketAddr::from((Ipv4Addr::LOCALHOST, 1981)),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum RelayTarget {
    Udp(SocketAddr),
    Beacon(u16),
    Trace(SocketAddr),
}

impl GatewayPolicy {
    pub fn validate_origin(&self, origin: Option<&str>) -> bool {
        if self.allowed_origins.is_empty() {
            return true;
        }
        let Some(orig) = origin else {
            return false;
        };
        let normalized = orig.trim().trim_end_matches('/');
        self.allowed_origins
            .iter()
            .any(|allowed| allowed == "*" || allowed.trim_end_matches('/').eq_ignore_ascii_case(normalized))
    }

    pub fn validate_token(&self, provided: Option<&str>) -> bool {
        let Some(expected) = self.auth_token.as_deref() else {
            return true;
        };
        let Some(actual) = provided else {
            return false;
        };
        constant_time_eq(expected.as_bytes(), actual.as_bytes())
    }

    pub fn is_udp_target_allowed(&self, addr: SocketAddr) -> bool {
        if addr.port() == 0 {
            return false;
        }
        if !self.allowed_ports.is_empty() && !self.allowed_ports.contains(&addr.port()) {
            return false;
        }
        let ip = addr.ip();
        if ip.is_unspecified() || ip.is_multicast() {
            return false;
        }
        if let IpAddr::V4(v4) = ip {
            if v4 == Ipv4Addr::BROADCAST {
                return false;
            }
        }
        self.allowed_cidrs.iter().any(|cidr| cidr.contains(&ip))
    }

    pub fn parse_request_target(&self, path_and_query: &str, header_token: Option<&str>) -> Result<RelayTarget, String> {
        let dummy = format!("https://gateway.local{}", if path_and_query.starts_with('/') { path_and_query } else { "/" });
        let parsed = Url::parse(&dummy).map_err(|e| format!("invalid request URI: {e}"))?;

        let query_token = parsed
            .query_pairs()
            .find(|(k, _)| k == "token")
            .map(|(_, v)| v.into_owned());
        let token_candidate = header_token.or(query_token.as_deref());
        if !self.validate_token(token_candidate) {
            return Err("unauthorized: missing or invalid auth token".to_string());
        }

        match parsed.path() {
            "/udp" => {
                let to_param = parsed
                    .query_pairs()
                    .find(|(k, _)| k == "to")
                    .map(|(_, v)| v.into_owned())
                    .ok_or_else(|| "missing 'to' query parameter".to_string())?;
                let target: SocketAddr = to_param
                    .parse()
                    .map_err(|_| format!("invalid 'to' IP:port '{to_param}'"))?;
                if !self.is_udp_target_allowed(target) {
                    return Err(format!("destination {target} denied by gateway CIDR/port allowlist"));
                }
                Ok(RelayTarget::Udp(target))
            }
            "/beacon" => {
                if !self.allow_beacon {
                    return Err("LAN beacon relay disabled by policy".to_string());
                }
                let port_str = parsed
                    .query_pairs()
                    .find(|(k, _)| k == "port")
                    .map(|(_, v)| v.into_owned())
                    .ok_or_else(|| "missing 'port' query parameter".to_string())?;
                let port: u16 = port_str
                    .parse()
                    .map_err(|_| format!("invalid beacon port '{port_str}'"))?;
                if !self.beacon_ports.contains(&port) {
                    return Err(format!("beacon port {port} denied by policy"));
                }
                Ok(RelayTarget::Beacon(port))
            }
            "/v1/trace" => {
                if !self.allow_trace {
                    return Err("Unreal Insights /v1/trace relay disabled by policy (enable --allow-trace)".to_string());
                }
                let target = if let Some(to_param) = parsed.query_pairs().find(|(k, _)| k == "to").map(|(_, v)| v.into_owned()) {
                    let addr: SocketAddr = to_param
                        .parse()
                        .map_err(|_| format!("invalid trace 'to' IP:port '{to_param}'"))?;
                    if !self.is_udp_target_allowed(addr) {
                        return Err(format!("trace upstream {addr} denied by gateway CIDR/port allowlist"));
                    }
                    addr
                } else {
                    self.insights_upstream
                };
                Ok(RelayTarget::Trace(target))
            }
            other => Err(format!("unsupported endpoint '{other}' (expected /udp, /beacon, or /v1/trace)")),
        }
    }
}

fn constant_time_eq(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() {
        return false;
    }
    let mut diff = 0u8;
    for (&x, &y) in a.iter().zip(b.iter()) {
        diff |= x ^ y;
    }
    diff == 0
}
