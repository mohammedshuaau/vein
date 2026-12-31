# The Rust kit

One file, `vein_ext.rs`, with nothing but `std`. It turns lists, grids, forms and "done" into the lines that Vein reads.

## Test
```sh
rustc --test vein_ext.rs -o /tmp/vein_rust_kit_test
/tmp/vein_rust_kit_test
rm -f /tmp/vein_rust_kit_test
```
