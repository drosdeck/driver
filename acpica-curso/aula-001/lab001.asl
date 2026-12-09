DefinitionBlock ("", "SSDT", 2, "POLI", "LAB00001", 0x00000001)
{
    Scope (\_SB)
    {
        Device (TREP)
        {
            Name (_HID, "POL0001")
            Name (INT0, 0x1234)
            Alias (INT0, ALS0)
            Name (STR0, "ACPICA Linux")
            Name (BUF0, Buffer (4) { 0x11, 0x22, 0x33, 0x44 })
            Name (PKG0, Package (3)
            {
                0x1234,
                Package (2) { 0xAA, 0xBB },
                "ACPICA"
            })
            Method (GETI, 0, NotSerialized) { Return (INT0) }
            Method (GETP, 0, NotSerialized) { Return (PKG0) }
            Method (SETI, 1, Serialized)
            {
                Store (Arg0, INT0)
                Return (INT0)
            }
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }
    }
}
