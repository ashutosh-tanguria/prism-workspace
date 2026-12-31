//! Platform-neutral, foreground Connect contract. Only approved, authenticated
//! duplex channels may cross this boundary. Providers own identity and pairing.
use crate::Result;
use std::{
    io::{Read, Write},
    net::IpAddr,
    path::Path,
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Direction {
    Send,
    Receive,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Role<'a> {
    Host { bind: IpAddr, qr: Option<&'a Path> },
    Join,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Protocol {
    SingleFileV1,
    ResumableV2,
}

pub trait Transport {
    type Channel: Read + Write;
    /// Reject unavailable protocols and declined sessions before returning.
    /// No source filename or local destination is supplied to the provider.
    fn approve(
        &self,
        protocol: Protocol,
        role: Role<'_>,
        direction: Direction,
    ) -> Result<Self::Channel>;
}
