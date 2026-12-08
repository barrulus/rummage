// OpenCL kernel
__kernel void add(__global const float* a, __global float* b) {
    int i = get_global_id(0);
    b[i] = a[i] + 1.0f; /* add one */
}
