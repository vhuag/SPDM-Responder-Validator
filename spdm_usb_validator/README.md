# spdm_usb_validator

Runs the conformance tests against an SPDM Responder that is reached through a
USB bulk OUT and bulk IN endpoint.

Work in progress. Windows only: the USB access is written for WinUSB.

## What a device must look like

There is no standard binding of SPDM to USB bulk transfers, so each device
carries SPDM messages in transfers of its own design. This program covers one
shape:

- one OUT transfer per SPDM request, one IN transfer per SPDM response;
- a fixed run of bytes before the SPDM message in each direction, which may be
  empty.

```
request transfer:  [request prefix][SPDM request]
response transfer: [response prefix][SPDM response]
```

A response that does not start with the response prefix is treated as a failed
receive. A device that puts a status there reports its errors that way.

What follows the prefix is one of two things:

- Without tags, the SPDM message itself. There is then no way to tell a secured
  message from a plain one, so no session can be tested.
- With `--plain-tag` and `--secured-tag`, one tag byte and then the SPDM
  message or, inside a session, the secured message of DSP0277:

  ```
  [plain tag][SPDM message]
  [secured tag][session id 4][length 2][encrypted: application length 2, SPDM message][MAC 16]
  ```

  The secured message has no sequence number field and no random padding, as in
  the PCI DOE binding.

An SPDM message longer than the transfer size is sent in chunks when both sides
support chunking.

Not covered: a device that splits one message over several transfers by other
means, adds a length or checksum that depends on the message, lays out secured
messages differently, uses control or interrupt transfers, or needs a command
sequence before it accepts SPDM.

The device must have WinUSB as its function driver, by an INF or by a Microsoft
OS descriptor. A device owned by another driver cannot be opened.

## Build

In an x64 Native Tools command prompt for Visual Studio, after
`git submodule update --init --recursive`:

```
mkdir build
cd build
cmake -G"NMake Makefiles" -DARCH=x64 -DTOOLCHAIN=VS -DTARGET=Release -DCRYPTO=mbedtls ..
nmake
```

The program is `build\bin\spdm_usb_validator.exe`.

The build above links the debug DLL C runtime, as every program of this
repository does, so it runs only on a PC with Visual Studio. For a program that
can be copied to another PC, add these to the `cmake` command line:

```
-DSPDM_USB_VALIDATOR_STATIC_CRT=ON -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
```

## Run

```
spdm_usb_validator --vid <hex> --pid <hex> [options]
spdm_usb_validator --path <device interface path> [options]
```

| Option | Meaning | Default |
|---|---|---|
| `--out-ep <hex>` | bulk OUT endpoint address | `01` |
| `--in-ep <hex>` | bulk IN endpoint address | `81` |
| `--request-prefix <hex>` | bytes sent before each SPDM request | none |
| `--response-prefix <hex>` | bytes a response starts with; removed before the SPDM response | none |
| `--plain-tag <hex>` | one byte before each SPDM message, after the prefix | no tags |
| `--secured-tag <hex>` | the same before a secured message; give both tags to test sessions | no tags |
| `--transfer-size <hex>` | largest SPDM message, or chunk of one, in one transfer | `1200` |
| `--max-message <hex>` | largest SPDM message; sent in chunks when longer than the transfer size | `3000` |
| `--timeout-ms <decimal>` | timeout of one transfer | `5000` |
| `--group <decimal>` | run only this test group; may be repeated | all groups |
| `--trace` | print each message | off |

Example, for a device that takes the SPDM request after one command byte
`0xA5` and answers with a two-byte zero status before the SPDM response:

```
spdm_usb_validator --vid 1234 --pid 5678 --request-prefix A5 --response-prefix 0000
```

The same device, when it also marks plain messages with `0x00` and secured
messages with `0x01`:

```
spdm_usb_validator --vid 1234 --pid 5678 --request-prefix A5 --response-prefix 0000 --plain-tag 00 --secured-tag 01
```

## Result

The test framework writes every assertion to `test.log` in the current
directory. The program prints the totals of each group and one summary line:

```
1470 assertions passed, 0 failed, 18 test cases not tested, 748 round trips over USB; details in test.log
```

Exit code 0: at least one assertion passed and none failed. 1: an assertion
failed, or nothing was checked because the device did not answer with SPDM.
2: bad command line. 3: the device could not be opened.

"Not tested" needs reading: the framework records a test case as not tested
when its setup fails, which is what happens for a capability the Responder does
not have (for example no key exchange), and also when the device stops
answering. `test.log` shows which.
