//! Read planning and the V13 read-only minifilter engine.
#![no_std]
#![deny(unsafe_op_in_unsafe_fn)]

mod abi;
mod cache;
#[cfg(feature = "replay")]
pub use cache::lab;
pub mod read_plan;
