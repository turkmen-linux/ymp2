# Compilation Projects Using libymp

This document provides detailed instructions on how to compile source code that utilizes the **libymp** library. It covers the necessary steps, compiler flags, and linking requirements to ensure successful compilation.

## Prerequisites
Before compiling your source code with **libymp**, ensure that you have:
- The **libymp** library installed on your system (refer to the building documentation for installation steps).
- A compatible C compiler (e.g., **GCC**, **Clang**).
- The development headers for **libymp** available in your include path.

## Compilation Steps
Follow these steps to compile your source code that uses the **libymp** library:

1. **Include the libymp Header**:  
   At the beginning of your source file, include the **libymp** header:
   ```c
   #include <core/ymp.h>
   ```

2. **Compile the Source Code**:  
   Use the following command to compile your source code. Replace `your_source_file.c` with the name of your source file:
   ```bash
   gcc -o your_program your_source_file.c $(pkg-config --cflags --libs ymp)
   ```
   Here, `$(pkg-config --cflags --libs ymp)` automatically retrieves the necessary compiler flags and linking options for the **libymp** library (the pkg-config file is installed as `ymp.pc`).

3. **Run the Compiled Program**:  
   After successful compilation, you can run your program:
   ```bash
   ./your_program
   ```

## Example Compilation
Here’s a complete example of compiling a simple program that uses **libymp**:

- **Source Code (example.c)**:
   ```c
   #include <core/ymp.h>

   int main() {
       Ymp *ymp = ymp_init();
       if (ymp == NULL) {
           return 1;
       }
       char *args[] = { "Hello from libymp!", NULL };
       ymp_add(ymp, "print", args);
       int status = ymp_run(ymp);
       ymp_unref(ymp);
       return status;
   }
   ```

- **Compilation Command**:
   ```bash
   gcc -o example example.c $(pkg-config --cflags --libs ymp)
   ```

- **Running the Program**:
   ```bash
   ./example
   ```

## Troubleshooting Compilation Issues
If you encounter issues during compilation, consider the following:
- Ensure that the **libymp** library is correctly installed and accessible.
- Check for any missing header files or libraries.
- Verify that you are using the correct compiler flags.
- Review any error messages for clues about what went wrong.

