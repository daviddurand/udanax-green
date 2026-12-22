################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../src/alloc.c \
../src/allocdebug.c \
../src/be.c \
../src/bed.c \
../src/bert.c \
../src/bzero.c \
../src/cashedisk.c \
../src/context.c \
../src/corediskin.c \
../src/corediskout.c \
../src/correspond.c \
../src/credel.c \
../src/disk.c \
../src/diskalloc.c \
../src/do1.c \
../src/do2.c \
../src/edit.c \
../src/entexit.c \
../src/fns.c \
../src/genf.c \
../src/get1.c \
../src/get1fe.c \
../src/get2.c \
../src/get2fe.c \
../src/granf1.c \
../src/granf2.c \
../src/init.c \
../src/insert.c \
../src/insertnd.c \
../src/makeroom.c \
../src/multiloaf.c \
../src/ndcuts.c \
../src/ndinters.c \
../src/orglinks.c \
../src/put.c \
../src/putfe.c \
../src/queues.c \
../src/rcfile.c \
../src/recombine.c \
../src/retrie.c \
../src/socketbe.c \
../src/spanf1.c \
../src/spanf2.c \
../src/split.c \
../src/sporgl.c \
../src/task.c \
../src/test.c \
../src/tumble.c \
../src/tumbleari.c \
../src/usefull.c \
../src/wisp.c \
../src/xumain.c 

OBJS += \
./src/alloc.o \
./src/allocdebug.o \
./src/be.o \
./src/bed.o \
./src/bert.o \
./src/bzero.o \
./src/cashedisk.o \
./src/context.o \
./src/corediskin.o \
./src/corediskout.o \
./src/correspond.o \
./src/credel.o \
./src/disk.o \
./src/diskalloc.o \
./src/do1.o \
./src/do2.o \
./src/edit.o \
./src/entexit.o \
./src/fns.o \
./src/genf.o \
./src/get1.o \
./src/get1fe.o \
./src/get2.o \
./src/get2fe.o \
./src/granf1.o \
./src/granf2.o \
./src/init.o \
./src/insert.o \
./src/insertnd.o \
./src/makeroom.o \
./src/multiloaf.o \
./src/ndcuts.o \
./src/ndinters.o \
./src/orglinks.o \
./src/put.o \
./src/putfe.o \
./src/queues.o \
./src/rcfile.o \
./src/recombine.o \
./src/retrie.o \
./src/socketbe.o \
./src/spanf1.o \
./src/spanf2.o \
./src/split.o \
./src/sporgl.o \
./src/task.o \
./src/test.o \
./src/tumble.o \
./src/tumbleari.o \
./src/usefull.o \
./src/wisp.o \
./src/xumain.o 

C_DEPS += \
./src/alloc.d \
./src/allocdebug.d \
./src/be.d \
./src/bed.d \
./src/bert.d \
./src/bzero.d \
./src/cashedisk.d \
./src/context.d \
./src/corediskin.d \
./src/corediskout.d \
./src/correspond.d \
./src/credel.d \
./src/disk.d \
./src/diskalloc.d \
./src/do1.d \
./src/do2.d \
./src/edit.d \
./src/entexit.d \
./src/fns.d \
./src/genf.d \
./src/get1.d \
./src/get1fe.d \
./src/get2.d \
./src/get2fe.d \
./src/granf1.d \
./src/granf2.d \
./src/init.d \
./src/insert.d \
./src/insertnd.d \
./src/makeroom.d \
./src/multiloaf.d \
./src/ndcuts.d \
./src/ndinters.d \
./src/orglinks.d \
./src/put.d \
./src/putfe.d \
./src/queues.d \
./src/rcfile.d \
./src/recombine.d \
./src/retrie.d \
./src/socketbe.d \
./src/spanf1.d \
./src/spanf2.d \
./src/split.d \
./src/sporgl.d \
./src/task.d \
./src/test.d \
./src/tumble.d \
./src/tumbleari.d \
./src/usefull.d \
./src/wisp.d \
./src/xumain.d 


# Each subdirectory must supply rules for building sources it contributes
src/%.o: ../src/%.c
	@echo 'Building file: $<'
	@echo 'Invoking: GCC C Compiler'
	gcc -O0 -g3 -Wall -c -fmessage-length=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$(@:%.o=%.d)" -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


