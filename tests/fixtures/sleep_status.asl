// Record actual AML arguments across repeated S3 transitions in a RAM mailbox.
DefinitionBlock ("", "SSDT", 2, "WYZAR", "SSTTEST", 1)
{
    Scope (\_SI)
    {
        // QEMU's revision-1 DSDT uses 32-bit AML integers even when this
        // SSDT is revision 2. Use rolling history plus an independent count.
        OperationRegion (SSRM, SystemMemory, 0x80030, 12)
        Field (SSRM, DWordAcc, NoLock, Preserve) { HIST, 32, CALL, 32, LAST, 32 }
        Store (Zero, HIST)
        Store (Zero, CALL)
        Method (_SST, 1, Serialized)
        {
            ShiftLeft (HIST, 4, HIST)
            Or (HIST, Arg0, HIST)
            Increment (CALL)
            Store (Arg0, LAST)
        }
    }
}
