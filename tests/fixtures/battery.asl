// Test-only RAM mailbox at 0x80000 (conventional memory excluded by Wyzar PMM).
// Injected by -acpitable. No persistent disk or real EC is accessed.
DefinitionBlock ("", "SSDT", 2, "WYZAR", "BATTEST", 1) {
    Scope (\_SB) {
        Device (TEC0) {
            Name (_HID, "PNP0C09")
            Name (_CRS, ResourceTemplate () {
                IO (Decode16, 0x62, 0x62, 1, 1)
                IO (Decode16, 0x66, 0x66, 1, 1)
            })
            OperationRegion (DUM0, EmbeddedControl, 0, 1)
            Field (DUM0, ByteAcc, NoLock, Preserve) { DUMY,8 }
            OperationRegion (TST0, SystemMemory, 0x80020, 4)
            Field (TST0, DWordAcc, NoLock, Preserve) { ARGT,32 }
            Method (_REG,2) {
                // Called from native code with space=3 and connection=1.
                // Match the E470 MHKM pattern that modifies its argument.
                Decrement (Arg0)
                Store (Add (Arg0, Arg1), ARGT)
            }
        }
        Device (TAC0) {
            Name (_HID, "ACPI0003")
            OperationRegion (MBX0, SystemMemory, 0x80000, 32)
            Field (MBX0, DWordAcc, NoLock, Preserve) {
                ACST,32, PRES,32, BSTS,32, RATE,32, REMN,32, FULL,32, FAIL,32, BIXF,32
            }
            Method (_PSR,0) { Return (ACST) }
        }
        Device (TBAT) {
            Name (_HID, "PNP0C0A")
            Name (BAD0, Package (1) {"invalid"})
            Method (_STA,0) { If (\_SB.TAC0.PRES) { Return (0x1F) } Return (0x0F) }
            Method (_BIX,0) {
                If (\_SB.TAC0.BIXF) { Return (BAD0) }
                Local0 = Package (20) {0,0,60000,50000,1,12000,3000,1000,0,0,0,0,0,0,0,0,"Test","123","LION","Wyzar"}
                Local0[3] = \_SB.TAC0.FULL
                Return (Local0)
            }
            Method (_BIF,0) {
                Local0 = Package (13) {0,60000,50000,1,12000,3000,1000,1,1,"Test","123","LION","Wyzar"}
                Local0[2] = \_SB.TAC0.FULL
                Return (Local0)
            }
            Method (_BST,0) {
                If (\_SB.TAC0.FAIL) { Return (BAD0) }
                Local0 = Package (4) {0,0,0,12000}
                Local0[0] = \_SB.TAC0.BSTS
                Local0[1] = \_SB.TAC0.RATE
                Local0[2] = \_SB.TAC0.REMN
                Return (Local0)
            }
        }
    }
}
