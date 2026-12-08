# ESP-08A6C correction — Feature audit alignment

CI #94 failed in the independent native feature audit before the full C matrix.
The compiled server bit (262144) is now intentional for enabled builds, but
the audit's reservation inventory still classified it as forbidden. Remove
that reservation, retain strict expected-mask equality and bit-drift checks,
and explicitly test both disabled leakage and missing enabled server bits.
Default remains disabled. No changes to C production code, build flags or
sanitizer coverage. New CI is required to confirm the correction and run the
remaining matrix. The prepared public lifecycle tests are not included here.
