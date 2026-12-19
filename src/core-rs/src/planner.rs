//! Separate COFF unit for the mixed C/Rust regression host.
#![no_std]
#![deny(unsafe_op_in_unsafe_fn)]

mod abi;
pub mod read_plan;
