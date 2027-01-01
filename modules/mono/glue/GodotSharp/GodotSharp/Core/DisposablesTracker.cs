using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using Godot.NativeInterop;

#nullable enable

namespace Godot
{
    internal static class DisposablesTracker
    {
        private static volatile bool _isShutDown;

        /// <summary>
        /// Whether the engine is being torn down. Finalizers must not call into it anymore.
        /// </summary>
        internal static bool IsShutDown => _isShutDown;

        [UnmanagedCallersOnly]
        internal static void OnGodotShuttingDown()
        {
            try
            {
                OnGodotShuttingDownImpl();
            }
            catch (Exception e)
            {
                ExceptionUtils.LogException(e);
            }
        }

        private static void OnGodotShuttingDownImpl()
        {
            bool isStdoutVerbose;

            try
            {
                isStdoutVerbose = OS.IsStdOutVerbose();
            }
            catch (ObjectDisposedException)
            {
                // OS singleton already disposed. Maybe OnUnloading was called twice.
                isStdoutVerbose = false;
            }

            if (isStdoutVerbose)
                GD.Print("Unloading: Disposing tracked instances...");

            try
            {
                // The tracker can't find objects that are already waiting for their finalizer,
                // so let the finalizers release them while the engine is still running.
                GC.WaitForPendingFinalizers();

                // Dispose Godot Objects first, and only then dispose other disposables
                // like StringName, NodePath, Godot.Collections.Array/Dictionary, etc.
                // The Godot Object Dispose() method may need any of the later instances.

                // A Dispose() of user code may throw. That must not keep the other instances from
                // being disposed, nor the flag below from being set.

                foreach (object item in GodotObjectInstances.GetInstances())
                {
                    try
                    {
                        ((GodotObject)item).Dispose();
                    }
                    catch (Exception e)
                    {
                        ExceptionUtils.LogException(e);
                    }
                }

                foreach (object item in OtherInstances.GetInstances())
                {
                    try
                    {
                        ((IDisposable)item).Dispose();
                    }
                    catch (Exception e)
                    {
                        ExceptionUtils.LogException(e);
                    }
                }
            }
            finally
            {
                // Finalizers run in their own thread. Stop them from calling into the engine,
                // and wait for the one that may be running, before the engine is torn down.
                _isShutDown = true;
                GC.WaitForPendingFinalizers();
            }

            if (isStdoutVerbose)
                GD.Print("Unloading: Finished disposing tracked instances.");
        }

        /// <summary>
        /// A set of weakly referenced instances. Adding an instance returns a token that is needed to remove it.
        /// The set is split into several tables, each with its own lock, so that threads that create
        /// instances at the same time rarely wait for each other.
        /// </summary>
        private sealed class InstanceSet
        {
            private const int TableBits = 4;
            private const int TableCount = 1 << TableBits;
            private const int SlotBits = 31 - TableBits;
            private const int SlotMask = (1 << SlotBits) - 1;

            private sealed class Table
            {
                public GCHandle[] Handles = new GCHandle[64];
                public int[] FreeSlots = new int[64];
                public int FreeCount;
                // Slots below this index have been handed out at least once.
                public int UsedEnd;
            }

            private readonly Table[] _tables = new Table[TableCount];

            public InstanceSet()
            {
                for (int i = 0; i < TableCount; i++)
                {
                    _tables[i] = new Table();
                }
            }

            // Nothing that can wait for the finalizer thread may run while a table is locked,
            // because finalizers take the same locks to remove their instances. So no Dispose()
            // and no GC.WaitForPendingFinalizers() inside these locks.

            /// <summary>
            /// Adds an instance and stores its token, which is never 0, in <paramref name="token"/>.
            /// The token is stored while the table is locked, so that <see cref="GetInstances"/>
            /// never returns an instance that can't be removed yet.
            /// </summary>
            public void Add(object instance, ref int token)
            {
                GCHandle handle = GCHandle.Alloc(instance, GCHandleType.Weak);
                int tableIndex = System.Environment.CurrentManagedThreadId & (TableCount - 1);
                Table table = _tables[tableIndex];
                int slot;

                lock (table)
                {
                    if (table.FreeCount > 0)
                    {
                        slot = table.FreeSlots[--table.FreeCount];
                    }
                    else
                    {
                        slot = table.UsedEnd++;
                        if (slot == table.Handles.Length)
                        {
                            Array.Resize(ref table.Handles, slot * 2);
                        }
                    }

                    table.Handles[slot] = handle;
                    Volatile.Write(ref token, ((tableIndex << SlotBits) | slot) + 1);
                }
            }

            /// <summary>
            /// Removes the instance that was added with the given token. Must be called once per token.
            /// </summary>
            public void Remove(int token)
            {
                int value = token - 1;
                Table table = _tables[value >> SlotBits];
                int slot = value & SlotMask;
                GCHandle handle;

                lock (table)
                {
                    handle = table.Handles[slot];
                    table.Handles[slot] = default;

                    if (table.FreeCount == table.FreeSlots.Length)
                    {
                        Array.Resize(ref table.FreeSlots, table.FreeCount * 2);
                    }

                    table.FreeSlots[table.FreeCount++] = slot;
                }

                handle.Free();
            }

            /// <summary>
            /// Returns the instances that are alive right now. Within a table, instances that were
            /// added later mostly come first, so that an instance is disposed before the older
            /// ones it may use, such as singletons. The order is not exact, as slots are reused.
            /// </summary>
            public List<object> GetInstances()
            {
                var instances = new List<object>();

                foreach (Table table in _tables)
                {
                    lock (table)
                    {
                        for (int i = table.UsedEnd - 1; i >= 0; i--)
                        {
                            GCHandle handle = table.Handles[i];
                            if (handle.IsAllocated && handle.Target is object target)
                            {
                                instances.Add(target);
                            }
                        }
                    }
                }

                return instances;
            }
        }

        private static InstanceSet GodotObjectInstances { get; } = new();

        private static InstanceSet OtherInstances { get; } = new();

        public static void RegisterGodotObject(GodotObject godotObject, ref int token)
        {
            GodotObjectInstances.Add(godotObject, ref token);
        }

        public static void RegisterDisposable(IDisposable disposable, ref int token)
        {
            OtherInstances.Add(disposable, ref token);
        }

        /// <summary>
        /// Unregisters the owner of the given token field. Safe to call more than once and from
        /// several threads at the same time: only the first call finds the token.
        /// </summary>
        public static void UnregisterGodotObject(ref int token)
        {
            int taken = Interlocked.Exchange(ref token, 0);
            if (taken != 0)
            {
                GodotObjectInstances.Remove(taken);
            }
        }

        /// <inheritdoc cref="UnregisterGodotObject(ref int)"/>
        public static void UnregisterDisposable(ref int token)
        {
            int taken = Interlocked.Exchange(ref token, 0);
            if (taken != 0)
            {
                OtherInstances.Remove(taken);
            }
        }
    }
}
