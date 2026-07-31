# Custom HID Interfaces {#custom-hid-interfaces}

The Custom HID Interfaces API lets a keyboard add one or more independent,
bidirectional HID interfaces to the USB configuration descriptor. It is useful
when a keyboard must expose a vendor-specific protocol separately from QMK Raw
HID, for example to remain compatible with existing host software.

This is a low-level, ChibiOS-only API. It is not currently implemented by the
LUFA or V-USB protocol backends.

## Configuration {#custom-hid-interfaces-configuration}

Define `CUSTOM_HID_INTERFACES(X)` in the keyboard's `config.h`. It is an
X-macro list with one entry per interface:

```c
#define CUSTOM_HID_INTERFACES(X) \
    X(OEM, oem, 64U, 32U)
```

Multiple interfaces are declared by adding entries:

```c
#define CUSTOM_HID_INTERFACES(X) \
    X(OEM,   oem,   64U, 32U)   \
    X(EXTRA, extra, 32U, 24U)
```

Each entry has the following form:

```c
X(UPPER_NAME, api_suffix, endpoint_size, report_descriptor_size)
```

| Parameter | Description |
|-----------|-------------|
| `UPPER_NAME` | Unique uppercase C identifier used to generate internal interface and endpoint identifiers. |
| `api_suffix` | Unique lowercase C identifier used to generate the keyboard-facing symbols. |
| `endpoint_size` | Size in bytes of every interrupt IN and OUT transfer for this interface. |
| `report_descriptor_size` | Size in bytes of the interface's HID report descriptor array. |

The two names must be unique within the list. The endpoint size must be
supported by the selected USB controller and fit in a `uint8_t`.

`report_descriptor_size` describes the HID report descriptor itself; it is not
the size of a report transferred through the endpoint.

## Required Report Descriptor {#custom-hid-interfaces-report-descriptor}

For an entry whose `api_suffix` is `oem`, keyboard code must define this symbol:

```c
const uint8_t custom_hid_oem_report_descriptor[32] = {
    // HID report descriptor items
};
```

The symbol name is always generated as:

```c
custom_hid_<api_suffix>_report_descriptor
```

The array length must equal `report_descriptor_size`. A mismatched definition
causes a compile-time type conflict or an invalid USB descriptor.

## Receiving Reports {#custom-hid-interfaces-receiving}

Override the generated weak receive callback in keyboard code:

```c
void custom_hid_oem_receive(uint8_t *data, uint8_t length) {
    // length is the configured endpoint_size
}
```

The callback name is generated as:

```c
custom_hid_<api_suffix>_receive
```

Each callback is statically connected to the OUT endpoint generated for the
same list entry. No runtime interface lookup is performed.

## Sending Reports {#custom-hid-interfaces-sending}

Include `usb_main.h` and call the generated send function:

```c
uint8_t response[64] = {0};
custom_hid_oem_send(response, sizeof(response));
```

The function name is generated as:

```c
custom_hid_<api_suffix>_send
```

It returns `false` if `length` does not equal the configured `endpoint_size`,
or if the report could not be queued. HID reports have fixed transfer sizes;
short reports must be padded by the caller.

## Generated USB Resources {#custom-hid-interfaces-generated-resources}

Every entry generates:

- one HID interface;
- one interrupt IN endpoint;
- one interrupt OUT endpoint;
- one HID descriptor referencing the keyboard-provided report descriptor;
- one send function and one weak receive callback.

When `USB_ENDPOINTS_ARE_REORDERABLE` is defined, the IN and OUT directions may
share one logical endpoint number if the USB controller supports that layout.
Otherwise, each direction consumes a separate endpoint number. A build fails
if the complete USB configuration exceeds the controller's interface or
endpoint limits.

The API adds no runtime registration table: the interface descriptors,
endpoint lookup entries, and callback bindings are generated at compile time.
