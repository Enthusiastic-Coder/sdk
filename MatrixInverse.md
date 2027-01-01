# Matrix3x3 inversion (SDK-M1)

Use the checked interface with Matrix3x3F or Matrix3x3D.

```cpp
Matrix3x3D inverse;
if (!matrix.TryInverse(inverse)) return false;
// inverse may now be used
```

Input and output may alias. Failure leaves output unchanged. Existing Inverse() keeps its signature and returns a **zero sentinel** on failure. Check explicitly when failure matters. This changes failure semantics. Previously a determinant smaller in magnitude than float epsilon was replaced by one, returning the adjugate even for singular matrices.

The determinant scales cubically. For diag(.003,.004,.006) it is 7.2e-8 despite spectral condition 2. The old inverse gave .000024, .000018, .000012 instead of 333.3333, 250, 166.6667.

The inline implementation scales by the maximum absolute entry then partially pivots a fixed 3 by 6 Gauss-Jordan system. Float works in double. The inverse of the scaled matrix is divided by the input scale. Both signs of determinant and nonsymmetric inputs are supported. No allocations, additional data members or external dependencies.

Reject nonfinite inputs, zero scale, scaled pivots at or below scalar epsilon, nonfinite or overflowing inverse and estimated infinity condition times scalar epsilon >= 1/16. That last conservative screen reserves roughly four bits of precision at the boundary. It cannot guarantee application accuracy. Small components may round to zero. Subnormal handling depends on the floating-point environment. Check application residuals when needed. det() remains an unscaled arithmetic operation. No physical inertia rules apply.

## Reproduce on Windows

From the SDK root in an MSVC developer shell with Python 3, use a disposable output directory for objects and executables.

```bat
cl /O2 /EHsc /std:c++17 /Iinclude tests\MatrixInverse.cpp /Fo%TEMP%\MatrixInverse.obj /Fe%TEMP%\MatrixInverse.exe
python tests\validate.py %TEMP%\MatrixInverse.exe
```

For comparison compile the same driver with /DSDK_M1_BASELINE and /I pointing to an unmodified original SDK include directory. Pass that second executable as the last argument. Run either executable with bench for raw timing batches. The standard-library reference uses 100-digit Decimal cofactors on the rounded inputs. It checks both multiplication orders, sensitivity to scale, failed-output preservation and aliasing. The inverse is header-only so rebuild all affected translation units together.
